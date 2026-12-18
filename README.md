# Smart Garden Watering System

> "I saw a girl with a golden heart, and by the way, she is my mother."

Operating Systems course project written in C with **POSIX threads**,
**semaphores** and **mutex locks**.

The program simulates one day in a garden, from **06:00 to 22:00**. The
garden has five sections: Flowers, Vegetables, Fruits, Herbs and
Greenhouse. All five share **one water pump**, so only one sprinkler can
run at a time. One simulated minute takes 25 ms, so the whole day runs in
about 24 seconds.

## How to build and run

You need Linux, or Ubuntu running in WSL on Windows. The program does not
work with CodeBlocks/MinGW on Windows or on macOS, because they do not
support unnamed POSIX semaphores (`sem_init`).

**On Windows with VS Code:**

1. Open the project folder in VS Code.
2. Open a terminal: **Ctrl + `** (the key above Tab).
3. Type `wsl` and press Enter. Now you are in Ubuntu, inside the project folder.
4. Build and run:

```bash
make            # build the program
./garden        # run one day (about 24 seconds)
```

**Or from the Ubuntu app** (Start menu → Ubuntu):

```bash
cd "/mnt/d/Smart Garden Watering System"
make
./garden
```

The first time only, if `make` or `gcc` is missing, install them:

```bash
sudo apt update
sudo apt install build-essential
```

More examples:

```bash
./garden --seed 42                  # the same weather every time
./garden --weather demo             # hot morning, wind, then rain
./garden --weather rainy            # rain from 10:00 to 16:00
./garden --tank 60 --weather hot    # drought: LOW, CRITICAL, EMPTY alerts
./garden --policy priority          # another pump policy
./garden --quiet                    # only hourly lines, alerts and the report
make clean                          # delete the program and the output
```

Press **Ctrl + C** to stop a run early.

| Option | Default | Meaning |
|---|---|---|
| `--speed MS` | 25 | real milliseconds per simulated minute |
| `--seed N` | time | the same seed gives the same weather |
| `--policy NAME` | aging | pump policy: `fcfs`, `priority` or `aging` |
| `--tank LITERS` | 100 | size of the water tank |
| `--weather NAME` | random | `random`, `demo`, `rainy` or `hot` |
| `-q`, `--quiet` | off | hide the everyday events |

## The rules

| Rule | How the program follows it |
|---|---|
| Flowers 3, Vegetables 2, Fruits 2, Herbs 1 waterings a day | The day is cut into equal "windows", with one watering in each window |
| Greenhouse 1 or 2 waterings | Humidity below 50% gives 2, otherwise 1. Checked at 06:00 and again at 12:00 |
| Only one sprinkler at a time | One pump, given out by the pump scheduler thread with semaphores |
| Start at 06:00, finish by 22:00 | A watering only starts if it can end before 22:00 |
| At least 1 hour between waterings | Counted from the end of the last watering |
| No watering if the soil is wet | If moisture is at or above the threshold, the section waits |
| Use the water well | Sensor check, weather factor, dry soil gets more water, saving mode when the tank is low |

If a window ends without a watering, the report counts the reason:
soil wet, rain, water shortage, or missed.

## Extra features

**1. Weather changes the water amount.** The weather changes every 2 hours.

```
liters = base liters x weather factor x dryness factor x tank factor
```

| Weather | Water | Soil dries | Note |
|---|---|---|---|
| Hot and sunny | x1.30 | x1.8 | low greenhouse humidity, so 2 waterings |
| Windy | x1.15 | x1.3 | |
| Clear | x1.00 | x1.0 | |
| Cloudy | x0.80 | x0.6 | |
| Rainy | no outdoor watering | outdoor soil gets wetter | rain fills the tank |

**2. Low-water alerts.** The tank holds 100 L and gets 40 L more at 14:00.
Rain also fills it.

| Tank level | State | What happens |
|---|---|---|
| above 40% | NORMAL | normal watering |
| 20% to 40% | LOW | yellow alert, 75% of the normal water |
| 5% to 20% | CRITICAL | red alert, only very dry soil gets water |
| below 5% | EMPTY | red alert, no watering until a refill or rain |

**3. Statistics.** The program prints:
- one status line every hour;
- an end-of-day report with waterings, skips, liters, pump waiting times
  and a bar chart.

**4. Pump scheduler.** The pump is shared like a CPU. Three policies:
- `fcfs`: first come, first served.
- `priority`: the most important section first.
- `aging`: waiting time also counts, so no section waits forever.

**5. Logger.** All threads send their messages to one logger thread
through a buffer with 64 slots (the producer-consumer problem).

## Threads, semaphores and mutexes

There are 11 threads: clock, sensor, weather, 5 sections, pump scheduler,
tank monitor and logger.

| Semaphore | Start value | Used for |
|---|---|---|
| `pump_free` | 1 | the pump is free |
| `grant[i]` | 0 | tells section i that it is its turn |
| `request_count` | 0 | how many sections are waiting for the pump |
| `log_empty` / `log_full` | 64 / 0 | free and full slots in the log buffer |
| `alert_sem` | 0 | tank changes that are not printed yet |

| Mutex | Protects |
|---|---|
| `garden_mtx` | time, weather and the data of every section |
| `tank_mtx` | the water tank |
| `queue_mtx` | the queue of sections waiting for the pump |
| `log_mtx` | the log buffer |

Two rules stop deadlocks:
1. The locks are always taken in this order: garden, tank, queue, log.
2. A thread never waits on a semaphore while it holds a lock.

## Files

```
Makefile
README.md
include/   common.h  garden.h  tank.h  pump.h  weather.h  logger.h  stats.h
src/       main.c      start and stop the threads, read the options
           common.c    helper functions (locks, semaphores, sleep)
           garden.c    the 5 section threads and the watering rules
           sensor.c    the sensor thread (soil moisture, rain)
           clock.c     the clock thread (06:00 to 22:00)
           weather.c   the weather thread
           pump.c      the pump scheduler thread
           tank.c      the water tank and the tank monitor thread
           logger.c    the logger thread
           stats.c     hourly lines, report and CSV file
```

Each run writes three files to the `output/` folder:
- `watering_log.txt`: every event of the day;
- `alerts.log`: every tank alert;
- `report.csv`: one row per section, which you can open in Excel. The
  columns are `section, required, done, skipped_wet, skipped_rain,
  skipped_shortage, liters, avg_wait, max_wait, missed`.

## Checking that the program is correct

- The program checks its own rules while it runs. It stops with an error
  if two sprinklers ever run at the same time, or if a section is watered
  again less than 60 minutes after its last watering. The report also
  prints `max sprinklers at once = 1 (OK)`.
- **Data races.** `make debug` builds `./garden_debug` with
  ThreadSanitizer. Run `./garden_debug --speed 3`. If it prints no
  `WARNING: ThreadSanitizer` lines, no data races were found.
- **Memory leaks.** Install Valgrind once with `sudo apt install valgrind`,
  then run `valgrind --leak-check=full ./garden --speed 3`. A clean run
  ends with `All heap blocks were freed -- no leaks are possible`.

## If something goes wrong

| Problem | Fix |
|---|---|
| `make: command not found` or `gcc: not found` | `sudo apt update && sudo apt install build-essential` |
| `No such file or directory` after `cd` | put the folder path in quotes, because it has spaces |
| `'make' is not recognized` | you are still in Windows PowerShell; type `wsl` first |
| strange characters instead of colours | run with `./garden > out.txt` to get plain text, or use the VS Code terminal |
