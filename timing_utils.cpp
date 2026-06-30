#include "timing_utils.h"

#include <chrono>
#include <ctime>

extern std::chrono::steady_clock::time_point t_global_start;
extern pthread_mutex_t taskDoneMutex;
extern pthread_cond_t a_task_is_done;

long get_time_stamp(void)
{
	auto now = std::chrono::steady_clock::now();
	auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - t_global_start);
	return static_cast<long>(elapsed.count());
}
void timed_wait_for_task_complition(int timeInMs)
{
	auto deadline = std::chrono::system_clock::now() + std::chrono::milliseconds(timeInMs);
	auto deadline_seconds = std::chrono::time_point_cast<std::chrono::seconds>(deadline);
	auto deadline_nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - deadline_seconds);
	struct timespec timeToWait;
	timeToWait.tv_sec = static_cast<time_t>(deadline_seconds.time_since_epoch().count());
	timeToWait.tv_nsec = static_cast<long>(deadline_nanos.count());

	pthread_mutex_lock(&taskDoneMutex);
	pthread_cond_timedwait(&a_task_is_done, &taskDoneMutex, &timeToWait);
	pthread_mutex_unlock(&taskDoneMutex);
    /*
	if (rt==0)
		std::cout << "A task is done" << std::endl;
	else
		std::cout << "error code: " << rt << " - [Error Code 110 means it is a timeout]" << std::endl;
	*/
}
