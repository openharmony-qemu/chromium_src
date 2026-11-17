// Copyright 2021 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "services/network/public/cpp/url_loader_completion_status_mojom_traits.h"
#include "arkweb/build/features/features.h"

#include "mojo/public/cpp/base/byte_size_mojom_traits.h"
#include "mojo/public/cpp/base/time_mojom_traits.h"
#include "services/network/public/cpp/network_param_mojom_traits.h"
#if BUILDFLAG(ARKWEB_EXT_NAVIGATION)
#include "arkweb/chromium_ext/services/network/public/cpp/navigation_info_mojom_traits.h"
#endif

#include "services/network/public/cpp/ssl_info_mojom_traits.h"

namespace mojo {

bool StructTraits<network::mojom::BlockedByResponseReasonWrapperDataView,
                  network::mojom::BlockedByResponseReason>::
    Read(network::mojom::BlockedByResponseReasonWrapperDataView data,
         network::mojom::BlockedByResponseReason* out) {
  *out = data.reason();
  return true;
}

bool StructTraits<network::mojom::URLLoaderCompletionStatusDataView,
                  network::URLLoaderCompletionStatus>::
    Read(network::mojom::URLLoaderCompletionStatusDataView data,
         network::URLLoaderCompletionStatus* out) {
  if (!data.ReadCompletionTime(&out->completion_time) ||
      !data.ReadCorsErrorStatus(&out->cors_error_status) ||
      !data.ReadTrustTokenOperationStatus(&out->trust_token_operation_status) ||
      !data.ReadSslInfo(&out->ssl_info) ||
      !data.ReadBlockedByResponseReason(&out->blocked_by_response_reason) ||
      !data.ReadResolveErrorInfo(&out->resolve_error_info) ||
      !data.ReadEncodedDataLength(&out->encoded_data_length) ||
      !data.ReadEncodedBodyLength(&out->encoded_body_length) ||
      !data.ReadDecodedBodyLength(&out->decoded_body_length)) {
    return false;
  }

#if BUILDFLAG(ARKWEB_EXT_NAVIGATION)
  if (!data.ReadNavigationInfo(&out->navigation_info)) {
    return false;
  }
#endif

  out->error_code = data.error_code();
  out->extended_error_code = data.extended_error_code();
  out->exists_in_cache = data.exists_in_cache();
  out->should_report_orb_blocking = data.should_report_orb_blocking();
  out->should_collapse_initiator = data.should_collapse_initiator();
#if BUILDFLAG(ARKWEB_EX_DOWNLOAD)
  out->abort_due_to_cef_browser_destroyed = data.abort_due_to_cef_browser_destroyed();
#endif  //  ARKWEB_EX_DOWNLOAD
#if BUILDFLAG(ARKWEB_EX_FALLBACK_PROXY)
  out->used_fallback_proxy = data.used_fallback_proxy();
  out->needs_reload_with_fallback_proxy =
      data.needs_reload_with_fallback_proxy();
#endif
#if BUILDFLAG(ARKWEB_SCHEME_HANDLER)
  out->custom_error_code = data.custom_error_code();
#endif
  return true;
}

}  // namespace mojo
