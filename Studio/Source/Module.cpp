#include "Shalltear.h"

#include "Audio/MasterOutput.h"

namespace {
	void RegisterCoreExtensions(const void* owner) {
		daw::MasterOutput::Register(owner);
	}
}

SLT_IMPLEMENT_MODULE(MSDAW)
SLT_IMPLEMENT_CORE_EXTENSIONS(&RegisterCoreExtensions)
