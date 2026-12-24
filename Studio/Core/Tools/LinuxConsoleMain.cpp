#include "Base/Process.h"
#include "Console/Console.h"
#include "Engine/WorkerPool.h"

#include <sys/prctl.h>
#include <unistd.h>

#include <cstdio>

int main() {
	prctl(PR_SET_DUMPABLE, 0);
	const daw::FlushDenormals guard;
	const int code = daw::console::Run(daw::GetProcessArguments());
	std::fflush(stdout);
	std::fflush(stderr);
	_exit(code);
}
