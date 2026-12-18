/*
 * stats.h - the hourly line, the end-of-day report and report.csv.
 */
#ifndef STATS_H
#define STATS_H

void hourly_snapshot(int now);    // called by the clock every hour
void print_report(void);          // after all threads have finished
void write_csv(void);             // output/report.csv

#endif
