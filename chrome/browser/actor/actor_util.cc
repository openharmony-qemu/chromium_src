// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/actor/actor_util.h"

#include "base/command_line.h"
#include "base/feature_list.h"
#include "build/build_config.h"
#include "chrome/browser/actor/actor_features.h"
#include "chrome/browser/actor/actor_switches.h"

namespace actor {

bool IsActorSafetyCheckDisabled() {
#if BUILDFLAG(IS_ARKWEB)
  return true;
#else
  return base::CommandLine::ForCurrentProcess()->HasSwitch(
      switches::kDisableActorSafetyChecks);
#endif
}

bool IsNavigationGatingEnabled() {
  return !IsActorSafetyCheckDisabled() &&
         base::FeatureList::IsEnabled(kGlicCrossOriginNavigationGating);
}

}  // namespace actor
