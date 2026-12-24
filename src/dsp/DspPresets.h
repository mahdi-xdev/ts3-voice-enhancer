#pragma once

#include "dsp/DspTypes.h"

namespace ts3ve::dsp {

EnhancerParams GetPresetParams(PresetId preset) noexcept;
const char* PresetDescription(PresetId preset) noexcept;

} // namespace ts3ve::dsp
