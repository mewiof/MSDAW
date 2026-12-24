#pragma once

#include "Base/Types.h"

#include <sound/asequencer.h>

#include <optional>

namespace daw {
	std::optional<u32> ReadSequencerEvent(const snd_seq_event& event);
}
