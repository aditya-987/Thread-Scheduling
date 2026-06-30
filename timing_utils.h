#ifndef __TIMING_UTILS_H
#define __TIMING_UTILS_H

#include <stdio.h>
#include <stdlib.h>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>

#define MSEC(x) x*1000


long get_time_stamp(void);
void timed_wait_for_task_complition(int timeInMs);


#endif
