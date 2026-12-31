/* Lets a function outside the simulator follow a transient analysis, and
   change its voltage sources while it runs. */
#ifndef SYNC_H
#define SYNC_H
#define SYNC_MAXWATCH 64
#define SYNC_MAXDRIVE 64

/* Called at time 0, then each time a watched signal crosses a threshold, and
   at the time that the last call returned. Returns the next time to be called
   even if nothing crosses, or a negative number. values has 0, 1, or 2 if the
   signal has been between its thresholds since the start. */
typedef double (*sync_function)(double time, const unsigned char *values,
    int count);

/* Sets the function for the next runs, or NULL, and forgets the watches */
void sync_set(sync_function f);

/* Called by sp_simulate() */
void sync_reset(void);

/* Watches a signal such as "v(a)": it becomes 1 at high and 0 at low.
   Returns 0 on success. */
int sync_watch(const char *signal, double low, double high);

/* Only for the function: moves a voltage source to a new value, in the given
   time. If it's 0, uses the step of .tran, as PULSE does. Returns 0 on
   success, and -1 if the source doesn't exist. */
int sync_drive(const char *source, double volts, double rise);
#endif
