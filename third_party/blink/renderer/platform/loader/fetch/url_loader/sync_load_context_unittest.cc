// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "third_party/blink/renderer/platform/loader/fetch/url_loader/sync_load_context.h"

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/threading/thread.h"
#include "base/time/time.h"
#include "mojo/public/cpp/bindings/generic_pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/system/data_pipe_utils.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "third_party/blink/public/platform/resource_load_info_notifier_wrapper.h"
#include "third_party/blink/renderer/platform/loader/fetch/url_loader/resource_request_sender.h"
#include "third_party/blink/renderer/platform/loader/fetch/url_loader/sync_load_response.h"
#include "third_party/blink/renderer/platform/wtf/shared_buffer.h"
#include "third_party/bounds_checking_function/include/securec.h"

namespace blink {

namespace {
struct TestSyncLoadContextParameter {
  network::ResourceRequest* request = nullptr;
  SyncLoadResponse* response = nullptr;
  SyncLoadContext** context_for_redirect = nullptr;
  std::string expected_data;
  base::WaitableEvent* redirect_or_response_event = nullptr;
  scoped_refptr<base::SingleThreadTaskRunner> task_runner = nullptr;
  base::ReadOnlySharedMemoryRegion region;
  uint64_t buffer_size = 0;
};

class TestSharedURLLoaderFactory : public network::TestURLLoaderFactory,
                                   public network::SharedURLLoaderFactory {
 public:
  // mojom::URLLoaderFactory implementation.
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> receiver,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& url_request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override {
    network::TestURLLoaderFactory::CreateLoaderAndStart(
        std::move(receiver), request_id, options, url_request,
        std::move(client), traffic_annotation);
  }

  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory>) override {
    NOTREACHED();
  }

  std::unique_ptr<network::PendingSharedURLLoaderFactory> Clone() override {
    NOTREACHED();
  }

 private:
  friend class base::RefCounted<TestSharedURLLoaderFactory>;
  ~TestSharedURLLoaderFactory() override = default;
};

class MockPendingSharedURLLoaderFactory
    : public network::PendingSharedURLLoaderFactory {
 public:
  explicit MockPendingSharedURLLoaderFactory()
      : factory_(base::MakeRefCounted<TestSharedURLLoaderFactory>()) {}

  scoped_refptr<TestSharedURLLoaderFactory> factory() const { return factory_; }

 protected:
  scoped_refptr<network::SharedURLLoaderFactory> CreateFactory() override {
    return factory_;
  }

  scoped_refptr<TestSharedURLLoaderFactory> factory_;
};

class MockResourceRequestSender : public ResourceRequestSender {
 public:
  void CreatePendingRequest(scoped_refptr<ResourceRequestClient> client) {
    client_ = std::move(client);
  }

  void DeletePendingRequest(
      scoped_refptr<base::SequencedTaskRunner> task_runner) override {
    client_.reset();
  }

 private:
  scoped_refptr<ResourceRequestClient> client_;
};

#if BUILDFLAG(ARKWEB_UNITTESTS) && BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)
// Counts the ReportManager calls made by SyncLoadContext over mojo.
class FakeReportManager : public cef::mojom::ReportManager {
 public:
  void ReportKeyThread(int32_t status,
                       int32_t process_id,
                       int32_t thread_id,
                       int32_t role) override {
    report_key_thread_count_++;
  }

  void AddRtg(const std::vector<int32_t>& tids) override {
    add_rtg_count_++;
    last_tids_ = tids;
  }

  void FetchBegin() override { fetch_begin_count_++; }

  void FetchEnd() override { fetch_end_count_++; }

  int report_key_thread_count() const { return report_key_thread_count_; }
  int add_rtg_count() const { return add_rtg_count_; }
  int fetch_begin_count() const { return fetch_begin_count_; }
  int fetch_end_count() const { return fetch_end_count_; }
  const std::vector<int32_t>& last_tids() const { return last_tids_; }

 private:
  int report_key_thread_count_ = 0;
  int add_rtg_count_ = 0;
  int fetch_begin_count_ = 0;
  int fetch_end_count_ = 0;
  std::vector<int32_t> last_tids_;
};

// Minimal RenderThread implementation that records the receivers passed to
// BindHostReceiver().
class FakeRenderThread : public content::RenderThread {
 public:
  FakeRenderThread() = default;
  ~FakeRenderThread() override = default;

  void RecordAction(const base::UserMetricsAction&) override {}
  void RecordComputedAction(const std::string&) override {}
  void BindHostReceiver(mojo::GenericPendingReceiver receiver) override {
    bind_host_receiver_count_++;
    if (auto report_manager_receiver =
            receiver.As<cef::mojom::ReportManager>()) {
      report_manager_receiver_ = std::move(report_manager_receiver);
    }
  }
  scoped_refptr<base::SingleThreadTaskRunner> GetIOTaskRunner() override {
    return nullptr;
  }
  void SetFieldTrialGroup(const std::string&, const std::string&) override {}

  IPC::SyncChannel* GetChannel() override { return nullptr; }
  std::string GetLocale() override { return std::string(); }
  bool GenerateFrameRoutingID(int32_t&,
                              blink::LocalFrameToken&,
                              base::UnguessableToken&,
                              blink::DocumentToken&) override {
    return false;
  }
  void AddObserver(content::RenderThreadObserver*) override {}
  void RemoveObserver(content::RenderThreadObserver*) override {}
  int PostTaskToAllWebWorkers(base::RepeatingClosure) override { return 0; }
  base::WaitableEvent* GetShutdownEvent() override { return nullptr; }
  int32_t GetClientId() override { return 0; }
  blink::WebString GetUserAgent() override { return blink::WebString(); }
  const blink::UserAgentMetadata& GetUserAgentMetadata() override {
    return user_agent_metadata_;
  }
  void WriteIntoTrace(
      perfetto::TracedProto<perfetto::protos::pbzero::RenderProcessHost>)
      override {}

  // content::RenderThreadOhos implementation:
#if BUILDFLAG(ARKWEB_READER_MODE)
  const blink::mojom::ReaderModeConfig* GetReaderModeConfig() override {
    return nullptr;
  }
#endif

  int bind_host_receiver_count() const { return bind_host_receiver_count_; }
  mojo::PendingReceiver<cef::mojom::ReportManager> TakeReportManagerReceiver() {
    return std::move(report_manager_receiver_);
  }

 private:
  int bind_host_receiver_count_ = 0;
  mojo::PendingReceiver<cef::mojom::ReportManager> report_manager_receiver_;
  blink::UserAgentMetadata user_agent_metadata_;
};
#endif  // BUILDFLAG(ARKWEB_UNITTESTS) &&
        // BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)

}  // namespace

class SyncLoadContextTest : public testing::Test {
 public:
  SyncLoadContextTest() : loading_thread_("loading thread") {}

  void SetUp() override {
    ASSERT_TRUE(loading_thread_.StartAndWaitForTesting());
  }

  void StartAsyncWithWaitableEventOnLoadingThread(
      std::unique_ptr<network::ResourceRequest> request,
      std::unique_ptr<network::PendingSharedURLLoaderFactory> pending_factory,
      SyncLoadResponse* out_response,
      SyncLoadContext** context_for_redirect,
      base::WaitableEvent* redirect_or_response_event) {
    loading_thread_.task_runner()->PostTask(
        FROM_HERE,
        base::BindOnce(
            &SyncLoadContext::StartAsyncWithWaitableEvent, std::move(request),
            loading_thread_.task_runner(), TRAFFIC_ANNOTATION_FOR_TESTS,
            0 /* loader_options */, std::move(pending_factory),
            std::vector<std::unique_ptr<URLLoaderThrottle>>(), out_response,
            context_for_redirect, redirect_or_response_event,
            nullptr /* terminate_sync_load_event */,
            base::Seconds(60) /* timeout */,
            mojo::NullRemote() /* download_to_blob_registry */,
            Vector<String>() /* cors_exempt_header_list */,
            std::make_unique<ResourceLoadInfoNotifierWrapper>(
                /*resource_load_info_notifier=*/nullptr,
#if BUILDFLAG(ARKWEB_UNITTESTS)
                task_environment_.GetMainThreadTaskRunner()),
            nullptr));
#else
                task_environment_.GetMainThreadTaskRunner())));
#endif  // OHOS_UNITTESTS
  }

  static void RunSyncLoadContextViaDataPipe(
      network::ResourceRequest* request,
      SyncLoadResponse* response,
      SyncLoadContext** context_for_redirect,
      std::string expected_data,
      base::WaitableEvent* redirect_or_response_event,
      scoped_refptr<base::SingleThreadTaskRunner> task_runner) {
    DCHECK(task_runner->BelongsToCurrentThread());
    auto context = base::AdoptRef(new SyncLoadContext(
        request, std::make_unique<MockPendingSharedURLLoaderFactory>(),
        response, context_for_redirect, redirect_or_response_event,
        nullptr /* terminate_sync_load_event */,
        base::Seconds(60) /* timeout */,
#if BUILDFLAG(ARKWEB_UNITTESTS)
        mojo::NullRemote() /* download_to_blob_registry */, task_runner,
        nullptr));
#else
        mojo::NullRemote() /* download_to_blob_registry */, task_runner));
#endif  // OHOS_UNITTESTS

    auto mock_resource_request_sender =
        std::make_unique<MockResourceRequestSender>();
    mock_resource_request_sender->CreatePendingRequest(context);
    context->resource_request_sender_ = std::move(mock_resource_request_sender);

    mojo::ScopedDataPipeProducerHandle producer_handle;
    mojo::ScopedDataPipeConsumerHandle consumer_handle;
    EXPECT_EQ(MOJO_RESULT_OK,
              mojo::CreateDataPipe(nullptr /* options */, producer_handle,
                                   consumer_handle));

    // Simulate the response.
    context->OnReceivedResponse(network::mojom::URLResponseHead::New(),
                                std::move(consumer_handle),
                                /*cached_metadata=*/std::nullopt);
    context->OnCompletedRequest(network::URLLoaderCompletionStatus(net::OK));

    mojo::BlockingCopyFromString(expected_data, producer_handle);
  }

  static void TestOnTransferDataWithSharedMemory(
      TestSyncLoadContextParameter& parameter) {
    DCHECK(parameter.task_runner->BelongsToCurrentThread());
    auto context = base::AdoptRef(new SyncLoadContext(
        parameter.request,
        std::make_unique<MockPendingSharedURLLoaderFactory>(),
        parameter.response, parameter.context_for_redirect,
        parameter.redirect_or_response_event,
        nullptr /* terminate_sync_load_event */,
        base::Seconds(60) /* timeout */,
#if BUILDFLAG(ARKWEB_UNITTESTS)
        mojo::NullRemote() /* download_to_blob_registry */,
        parameter.task_runner, nullptr));
#else
        mojo::NullRemote() /* download_to_blob_registry */,
        parameter.task_runner));
#endif  // OHOS_UNITTESTS

    auto mock_resource_request_sender =
        std::make_unique<MockResourceRequestSender>();
    mock_resource_request_sender->CreatePendingRequest(context);
    context->resource_request_sender_ = std::move(mock_resource_request_sender);

    mojo::ScopedDataPipeProducerHandle producer_handle;
    mojo::ScopedDataPipeConsumerHandle consumer_handle;
    EXPECT_EQ(MOJO_RESULT_OK,
              mojo::CreateDataPipe(nullptr /* options */, producer_handle,
                                   consumer_handle));

    // Simulate the response.
    context->OnTransferDataWithSharedMemory(std::move(parameter.region),
                                            parameter.buffer_size);

    mojo::BlockingCopyFromString(parameter.expected_data, producer_handle);
  }

#if BUILDFLAG(ARKWEB_UNITTESTS) && BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)
  // Creates a SyncLoadContext on the current (main test) thread.
  scoped_refptr<SyncLoadContext> CreateSyncLoadContext(
      network::ResourceRequest* request,
      SyncLoadResponse* response,
      SyncLoadContext** context_for_redirect,
      base::WaitableEvent* redirect_or_response_event,
      content::RenderThread* render_thread) {
    return base::AdoptRef(new SyncLoadContext(
        request, std::make_unique<MockPendingSharedURLLoaderFactory>(),
        response, context_for_redirect, redirect_or_response_event,
        nullptr /* terminate_sync_load_event */,
        base::Seconds(60) /* timeout */,
        mojo::NullRemote() /* download_to_blob_registry */,
        task_environment_.GetMainThreadTaskRunner(), render_thread));
  }

  static void CallOnTransferDataWithSharedMemory(
      SyncLoadContext* context,
      base::ReadOnlySharedMemoryRegion region,
      uint64_t buffer_size) {
    context->OnTransferDataWithSharedMemory(std::move(region), buffer_size);
  }
#endif  // BUILDFLAG(ARKWEB_UNITTESTS) &&
        // BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)

 protected:
  base::test::TaskEnvironment task_environment_;
  base::Thread loading_thread_;
};

TEST_F(SyncLoadContextTest, StartAsyncWithWaitableEvent) {
  GURL expected_url = GURL("https://example.com");
  std::string expected_data = "foobarbaz";

  // Create and exercise SyncLoadContext on the |loading_thread_|.
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = expected_url;
  auto pending_factory = std::make_unique<MockPendingSharedURLLoaderFactory>();
  pending_factory->factory()->AddResponse(expected_url.spec(), expected_data);
  SyncLoadResponse response;
  SyncLoadContext* context_for_redirect = nullptr;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  StartAsyncWithWaitableEventOnLoadingThread(
      std::move(request), std::move(pending_factory), &response,
      &context_for_redirect, &redirect_or_response_event);

  // Wait until the response is received.
  redirect_or_response_event.Wait();

  // Check if |response| is set properly after the WaitableEvent fires.
  EXPECT_EQ(net::OK, response.error_code);
  ASSERT_TRUE(response.data);
  EXPECT_EQ(expected_data,
            std::string(response.data->begin()->data(), response.data->size()));
}

TEST_F(SyncLoadContextTest, ResponseBodyViaDataPipe) {
  GURL expected_url = GURL("https://example.com");
  std::string expected_data = "foobarbaz";

  // Create and exercise SyncLoadContext on the |loading_thread_|.
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = expected_url;
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;
  loading_thread_.task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(&SyncLoadContextTest::RunSyncLoadContextViaDataPipe,
                     request.get(), &response, &context_for_redirect,
                     expected_data, &redirect_or_response_event,
                     loading_thread_.task_runner()));

  // Wait until the response is received.
  redirect_or_response_event.Wait();

  // Check if |response| is set properly after the WaitableEvent fires.
  EXPECT_EQ(net::OK, response.error_code);
  ASSERT_TRUE(response.data);
  EXPECT_EQ(expected_data,
            std::string(response.data->begin()->data(), response.data->size()));
}

TEST_F(SyncLoadContextTest, OnTransferDataWithSharedMemory_RegionIsValid) {
  GURL expected_url = GURL("https://example.com");
  std::string expected_data = "foobarbaz";

  // Create and exercise SyncLoadContext on the |loading_thread_|.
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = expected_url;
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;
  base::ReadOnlySharedMemoryRegion region;
  uint64_t buffer_size = 0;
  TestSyncLoadContextParameter parameter{request.get(),
                                         &response,
                                         &context_for_redirect,
                                         expected_data,
                                         &redirect_or_response_event,
                                         loading_thread_.task_runner(),
                                         std::move(region),
                                         buffer_size};

  loading_thread_.task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(&SyncLoadContextTest::TestOnTransferDataWithSharedMemory,
                     std::ref(parameter)));

  // Wait until the response is received.
  redirect_or_response_event.Wait();

  // Check if |response| is set properly after the WaitableEvent fires.
  EXPECT_EQ(net::ERR_FAILED, response.error_code);
}

TEST_F(SyncLoadContextTest, OnTransferDataWithSharedMemory_MappingValid) {
  GURL expected_url = GURL("https://example.com");
  std::string expected_data = "foobarbaz";

  // Create and exercise SyncLoadContext on the |loading_thread_|.
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = expected_url;
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;

  auto mapping_region =
      base::ReadOnlySharedMemoryRegion::Create(expected_data.size());
  if (memcpy_s(mapping_region.mapping.GetMemoryAs<uint8_t>(),
               expected_data.size(), expected_data.c_str(),
               expected_data.size()) == EOK) {
    TestSyncLoadContextParameter parameter{request.get(),
                                           &response,
                                           &context_for_redirect,
                                           expected_data,
                                           &redirect_or_response_event,
                                           loading_thread_.task_runner(),
                                           std::move(mapping_region.region),
                                           expected_data.size()};

    loading_thread_.task_runner()->PostTask(
        FROM_HERE,
        base::BindOnce(&SyncLoadContextTest::TestOnTransferDataWithSharedMemory,
                       std::ref(parameter)));

    // Wait until the response is received.
    redirect_or_response_event.Wait();

    // Check if |response| is set properly after the WaitableEvent fires.
    EXPECT_EQ(net::OK, response.error_code);
    ASSERT_TRUE(response.data);
    EXPECT_EQ(expected_data, std::string(response.data->begin()->data(),
                                         response.data->size()));
  }
}

#if BUILDFLAG(ARKWEB_UNITTESTS) && BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)
// SyncLoadContextExt() with a null RenderThread must neither bind the
// ReportManager remote nor report anything.
TEST_F(SyncLoadContextTest, SyncLoadContextExt_NullRenderThread) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL("https://example.com");
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;

  auto context =
      CreateSyncLoadContext(request.get(), &response, &context_for_redirect,
                            &redirect_or_response_event,
                            /*render_thread=*/nullptr);

  // The construction already ran SyncLoadContextExt() with a null
  // RenderThread; the remote must still be unbound, and an explicit null
  // BindRemote() call must remain a no-op.
  EXPECT_FALSE(context->report_manager_.is_bound());
  context->BindRemote(nullptr);
  EXPECT_FALSE(context->report_manager_.is_bound());
}

// BindRemote() with a valid RenderThread binds the ReportManager remote, and
// a second BindRemote() call is skipped because the remote is already bound.
TEST_F(SyncLoadContextTest, BindRemote_ValidRenderThread_BindsOnce) {
  FakeRenderThread render_thread;
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL("https://example.com");
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;

  auto context =
      CreateSyncLoadContext(request.get(), &response, &context_for_redirect,
                            &redirect_or_response_event, &render_thread);

  // The construction already bound the remote via SyncLoadContextExt().
  EXPECT_EQ(1, render_thread.bind_host_receiver_count());
  EXPECT_TRUE(context->report_manager_.is_bound());
  EXPECT_TRUE(render_thread.TakeReportManagerReceiver().is_valid());

  // Binding again must be skipped (report_manager_ is already bound).
  context->BindRemote(&render_thread);
  EXPECT_EQ(1, render_thread.bind_host_receiver_count());
}

// SyncLoadContextExt() with a bound remote reports the thread ids and
// fetch lifecycle to the ReportManager.
TEST_F(SyncLoadContextTest, SyncLoadContextExt_ValidRenderThread) {
  FakeReportManager report_manager;
  mojo::Receiver<cef::mojom::ReportManager> report_manager_receiver(
      &report_manager);
  FakeRenderThread render_thread;
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL("https://example.com");
  SyncLoadResponse response;
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;

  auto context =
      CreateSyncLoadContext(request.get(), &response, &context_for_redirect,
                            &redirect_or_response_event, &render_thread);

  // Attach the receiver captured by |render_thread| so that the AddRtg() and
  // FetchBegin() calls queued by SyncLoadContextExt() get dispatched.
  auto pending_receiver = render_thread.TakeReportManagerReceiver();
  ASSERT_TRUE(pending_receiver.is_valid());
  report_manager_receiver.Bind(std::move(pending_receiver));
  task_environment_.RunUntilIdle();

  EXPECT_EQ(1, report_manager.add_rtg_count());
  EXPECT_EQ(2u, report_manager.last_tids().size());
  EXPECT_EQ(1, report_manager.fetch_begin_count());
  EXPECT_EQ(0, report_manager.fetch_end_count());

  // Completing the request must report FetchEnd().
  context->CancelRedirect();
  task_environment_.RunUntilIdle();
  EXPECT_EQ(1, report_manager.fetch_end_count());
}

// Body data transferred through shared memory must be appended to data that
// is already present in the response.
TEST_F(SyncLoadContextTest,
       OnTransferDataWithSharedMemory_AppendToExistingData) {
  const std::string prefix = "prefix-";
  const std::string suffix = "suffix-data";
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL("https://example.com");
  SyncLoadResponse response;
  response.data =
      SharedBuffer::Create(base::span(prefix.data(), prefix.size()));
  base::WaitableEvent redirect_or_response_event(
      base::WaitableEvent::ResetPolicy::MANUAL,
      base::WaitableEvent::InitialState::NOT_SIGNALED);
  SyncLoadContext* context_for_redirect = nullptr;

  auto mapping_region = base::ReadOnlySharedMemoryRegion::Create(suffix.size());
  ASSERT_TRUE(mapping_region.mapping.IsValid());
  ASSERT_EQ(EOK, memcpy_s(mapping_region.mapping.GetMemoryAs<uint8_t>(),
                          suffix.size(), suffix.c_str(), suffix.size()));

  auto context =
      CreateSyncLoadContext(request.get(), &response, &context_for_redirect,
                            &redirect_or_response_event,
                            /*render_thread=*/nullptr);
  CallOnTransferDataWithSharedMemory(
      context.get(), std::move(mapping_region.region), suffix.size());

  // The transferred data must be appended to the pre-existing data.
  EXPECT_EQ(net::OK, response.error_code);
  ASSERT_TRUE(response.data);
  auto received_data = response.data->CopyAs<std::vector<char>>();
  EXPECT_EQ(prefix + suffix,
            std::string(received_data.begin(), received_data.end()));
  EXPECT_EQ(static_cast<int64_t>(suffix.size()),
            response.head->encoded_data_length);
}
#endif  // BUILDFLAG(ARKWEB_UNITTESTS) &&
        // BUILDFLAG(ARKWEB_RESOURCE_INTERCEPTION)
}  // namespace blink
