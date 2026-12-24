#include "Base/Thread.h"

#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>

namespace daw {
	void LowerThreadPriority() {
		setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 5);
	}

	AudioPriority::AudioPriority() {
		const sched_param wanted = {60};
		if (pthread_setschedparam(pthread_self(), SCHED_RR | SCHED_RESET_ON_FORK, &wanted) == 0)
			mHandle = this;
	}

	AudioPriority::~AudioPriority() {
		const sched_param usual = {0};
		if (mHandle)
			pthread_setschedparam(pthread_self(), SCHED_OTHER | SCHED_RESET_ON_FORK, &usual);
	}

	Semaphore::Semaphore() : mHandle(new sem_t) {
		sem_init((sem_t*)mHandle, 0, 0);
	}

	Semaphore::~Semaphore() {
		sem_destroy((sem_t*)mHandle);
		delete (sem_t*)mHandle;
	}

	void Semaphore::Release(u32 count) {
		for (u32 i = 0; i < count; ++i)
			sem_post((sem_t*)mHandle);
	}

	void Semaphore::Acquire() {
		while (sem_wait((sem_t*)mHandle) != 0 && errno == EINTR) {
		}
	}
}
