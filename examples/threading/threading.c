#include "threading.h"
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

// Optional: use these functions to add debug or error prints to your application
#define DEBUG_LOG(msg,...)
//#define DEBUG_LOG(msg,...) printf("threading: " msg "\n" , ##__VA_ARGS__)
#define ERROR_LOG(msg,...) printf("threading ERROR: " msg "\n" , ##__VA_ARGS__)

/**
 * @brief Sleep for a specified number of milliseconds
 * 
 * @param milliseconds 
 * @return true on success;
 * @return false when nanosleep fails with an error other than EINTR (interrupted by signal)
 */
static bool sleep_ms(int milliseconds)
{
    struct timespec remaining = {
        .tv_sec = milliseconds / 1000,
        .tv_nsec = (long)(milliseconds % 1000) * 1000000L
    };

    while (nanosleep(&remaining, &remaining) == -1) {
        if (errno != EINTR) {
            return false;
        }
    }

    return true;
}

void* threadfunc(void* thread_param)
{
    struct thread_data *thread_func_args = thread_param;

    // TODO: wait, obtain mutex, wait, release mutex as described by thread_data structure
    // hint: use a cast like the one below to obtain thread arguments from your parameter
    //struct thread_data* thread_func_args = (struct thread_data *) thread_param;

    // Initialize thread_complete_success to false at the start
    thread_func_args->thread_complete_success = false;

    // Wait for the specified time before attempting to obtain the mutex
    if (!sleep_ms(thread_func_args->wait_to_obtain_ms)) {
        return thread_func_args;
    }

    // Attempt to lock the mutex
    if (pthread_mutex_lock(thread_func_args->mutex) != 0) {
        return thread_func_args;
    }


    bool release_wait_succeeded = sleep_ms(thread_func_args->wait_to_release_ms);
    bool unlock_succeeded = pthread_mutex_unlock(thread_func_args->mutex) == 0;
    thread_func_args->thread_complete_success =
        release_wait_succeeded && unlock_succeeded;

    return thread_func_args;
}


bool start_thread_obtaining_mutex(pthread_t *thread, pthread_mutex_t *mutex,int wait_to_obtain_ms, int wait_to_release_ms)
{
    /**
     * TODO: allocate memory for thread_data, setup mutex and wait arguments, pass thread_data to created thread
     * using threadfunc() as entry point.
     *
     * return true if successful.
     *
     * See implementation details in threading.h file comment block
     */

    // Validate input parameters
    if (thread == NULL || mutex == NULL ||
        wait_to_obtain_ms < 0 || wait_to_release_ms < 0) {
        return false;
    }

    // Allocate memory for thread_data structure
    struct thread_data *thread_func_args = malloc(sizeof(*thread_func_args));
    if (thread_func_args == NULL) {
        return false;
    }

    thread_func_args->mutex = mutex;
    thread_func_args->wait_to_obtain_ms = wait_to_obtain_ms;
    thread_func_args->wait_to_release_ms = wait_to_release_ms;
    thread_func_args->thread_complete_success = false;

    // Create the thread
    int create_result = pthread_create(thread, NULL, threadfunc, thread_func_args);
    if (create_result != 0) {
        free(thread_func_args);
        return false;
    }

    return true;
}

