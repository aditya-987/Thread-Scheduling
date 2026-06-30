EXEC=p3_exec
CC=g++
CFLAGS=-I.

%.o: %.cpp
	$(CC) -c $< $(CFLAGS)

${EXEC}: main.o worker_threads.o thread_types.o timing_utils.o
	g++ -o ${EXEC} main.o worker_threads.o thread_types.o timing_utils.o -I. -lpthread

clean:
	rm -rf ./${EXEC}
	rm -rf ./*.o
