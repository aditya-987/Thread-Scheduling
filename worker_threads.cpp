#include "worker_threads.h"
#include "timing_utils.h"

#include <array>

extern pthread_mutex_t mutex;
extern pthread_mutex_t taskDoneMutex;

extern std::array<pthread_cond_t, 4> resume;
extern std::array<pthread_cond_t, 4> init;
extern pthread_cond_t a_task_is_done;
extern pthread_cond_t preempt_task;
extern int running_thread;
extern int preempt;
extern int num_of_alive_tasks;

extern int global_work; // DO NOT INITIALIZE!!

void *threadfunc(void *param)
{
	ThreadCtrlBlk* tcb = (ThreadCtrlBlk*) param;
	int iter = 1;
	int id = tcb->id;
	int fail = 0;
	bool first = true;
	bool terminate_thread = false;
	auto finish_thread_locked = [&]() {
		running_thread = -1;
		pthread_mutex_unlock(&mutex);

		pthread_mutex_lock(&taskDoneMutex);
		pthread_cond_signal(&a_task_is_done);
		pthread_mutex_unlock(&taskDoneMutex);

		if (preempt) {
			preempt = 0;
			pthread_cond_signal(&preempt_task);
		}
	};
	auto finish_thread_unlocked = [&]() {
		pthread_mutex_lock(&mutex);
		finish_thread_locked();
	};

	std::cout << " - [Thread " << id << "] Started" << std::endl;

	while (true) {
		pthread_mutex_lock(&mutex);

		// if we are globally finished end the thread
		if (global_work == 0) {
			pthread_mutex_unlock(&mutex);
			break;
		}

		// add the thread to the ready queue
		enqueue_ready_task(id);

		std::cout << "[" << get_time_stamp() << " ms][Thread " << id << "] Ready to be scheduled" << std::endl;

		// tell main process that the thread is ready
		if (first) {
			first = false;
			pthread_cond_signal(&init[id]);
		}

		// goes into sleep and waits for a signal from scheduler
		while (true) {
			pthread_cond_wait(&resume[id], &mutex);

			// start working if no other thread is working, or if we're shutting down
			if (running_thread == -1 || global_work == 0) break;
		}

		// if we are globally finished end the thread
		if (global_work == 0) {
			pthread_mutex_unlock(&mutex);

			// exit work loop
			break;
		}

		// the thread was scheduled and is now running
		running_thread = id;
		pthread_mutex_unlock(&mutex);

		// start the task
		std::cout << "[" << get_time_stamp() << " ms][Thread " << id << "] Starting task   (iteration " << iter << ") taking " << tcb->task_time << " ms" << std::endl;

		// run in 100 ms chunks to support preemption
		for (int i = 0; i < tcb->task_time / 100; i++) {
			pthread_mutex_lock(&mutex);
			bool should_stop = (global_work == 0);
			bool should_preempt = (preempt != 0);
			if (should_preempt) {
				preempt = 0;
			}
			pthread_mutex_unlock(&mutex);

			if (should_stop) {
				finish_thread_unlocked();
				return NULL;
			}

			if (should_preempt) {
				std::cout << "[" << get_time_stamp() << " ms][Thread " << id << "] Thread preempted" << std::endl;

				pthread_mutex_lock(&mutex);
				running_thread = -1;
				enqueue_ready_task(id);
				std::cout << "[" << get_time_stamp() << " ms][Thread " << id << "] Ready to be scheduled" << std::endl;
				pthread_cond_signal(&preempt_task);
				while (true) {
					pthread_cond_wait(&resume[id], &mutex);

					if (global_work == 0) {
						finish_thread_locked();
						return NULL;
					}
					// start working if no other thread is working
					if (running_thread == -1) break;
				}

				running_thread = id;
				pthread_mutex_unlock(&mutex);
				std::cout << "[" << get_time_stamp() << " ms][Thread " << id << "] Restarting task (iteration " << iter << ") with   " << (tcb->task_time - (i * 100)) << " ms remaining" << std::endl;
			}
			usleep(MSEC(100));
		}

		pthread_mutex_lock(&mutex);
		if (global_work == 0) {
			pthread_mutex_unlock(&mutex);
			break;
		}
		pthread_mutex_unlock(&mutex);

		long end_time = get_time_stamp();

		// task is completed
		std::cout << "[" << end_time << " ms][Thread " << id << "] Completed task  (iteration " << iter << ") taking " << tcb->task_time << " ms" << std::endl;

		// check if missed deadline (50ms slack)
		if (end_time > (tcb->deadline + 50)) {
			std::cout << "[" << end_time << " ms][Thread " << id << "] Task (iteration " << iter << ") missed its deadline!! (Deadline: " << tcb->deadline << " ms)" << std::endl;
			fail = 1;

			finish_thread_unlocked();
			break;
		}

		// find amount of time to wait to sync with the next iteration's period
		int sleep = iter * tcb->period - get_time_stamp();
		iter++;

		// set deadline for next iteration and change running_thread to availble
		pthread_mutex_lock(&mutex);
		tcb->deadline = iter * tcb->period;
		running_thread = -1;
		pthread_mutex_unlock(&mutex);

		// signal that the task is done for this iteration
		pthread_mutex_lock(&taskDoneMutex);
		pthread_cond_signal(&a_task_is_done);
		pthread_mutex_unlock(&taskDoneMutex);

		pthread_mutex_lock(&mutex);
		if (preempt) {
			preempt = 0;
			pthread_cond_signal(&preempt_task);
		}
		pthread_mutex_unlock(&mutex);

		// sleep until synced with next period
		if(sleep > 0) {
			usleep(MSEC(sleep));
		}
	}

	std::cout << " - [Thread " << id << "] Complete" << std::endl;
	if (fail) {
		pthread_mutex_lock(&mutex);
		num_of_alive_tasks--;
		pthread_mutex_unlock(&mutex);
		std::cout << " - [Thread " << id << "] Missed deadline" << std::endl;
	}

	return NULL;
}
