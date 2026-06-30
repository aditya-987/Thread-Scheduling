#ifndef __WORKER_THREADS_H
#define __WORKER_THREADS_H

#include <stdio.h>
#include <stdlib.h>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>
#include "thread_types.h"


void *threadfunc(void *parm);
void enqueue_ready_task(int id);
bool ready_queue_empty(void);
int ready_queue_front_id(void);
void pop_ready_task(void);
bool ready_task_higher_priority(int candidate_id, int running_id);




#endif
