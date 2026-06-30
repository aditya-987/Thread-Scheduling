#ifndef __THREAD_TYPES_H
#define __THREAD_TYPES_H

#include <stdio.h>
#include <stdlib.h>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>



class ThreadCtrlBlk
{
public:
	int id;
	long period;
	long task_time;

	long deadline;
};










#endif
