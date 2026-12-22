# NIIT-OS Simulator

NIIT-OS is a C++17 teaching simulator for the CS325L Operating Systems Lab at NASTP Institute of Information Technology. The Raylib desktop app opens directly to the lab menu. The console build provides the same algorithms and supports scripted runs on a terminal-only Linux system.

![NIIT-OS desktop menu showing six lab modules](screenshots/dashboard.png)

## What you can run

| View | What it demonstrates |
| --- | --- |
| CPU scheduling | FCFS, SJF, preemptive Priority, Round Robin, LJF and LRTF. Edit the RR quantum, compare average waiting times and inspect the Gantt schedules, process metrics and real `fork()` / `waitpid()` results. |
| Threads | A bounded producer–consumer buffer, writer-preference process table and a counter race. Inspect timestamped logs and compare the expected, unprotected and mutex-protected counts. |
| Deadlock | Banker’s safety and request checks, deadlock detection and least-cost recovery. Follow each grant, denial and victim in order. |
| Memory | Best Fit, Worst Fit and Next Fit. Compare final hole sizes and scroll through partition maps and fragmentation decisions. |
| Disk scheduling | FCFS, SCAN, C-SCAN and LOOK. Switch among head-movement plots and inspect the seek distance of each stop. |
| Automation | Build and run the full workload. Read sorted CPU waiting times, process state, SIGTERM exit status and file permissions in the app. |

## Run the desktop app

Use Ubuntu or WSL 2 with graphical app support. Install a C++ compiler, GNU Make, Bash, `pkg-config` and Raylib. The project was tested with Raylib 5.5 and WSLg. [Raylib Linux setup](https://github.com/raysan5/raylib/wiki/Working-on-GNU-Linux) · [Microsoft's WSL graphics guide](https://learn.microsoft.com/en-us/windows/wsl/tutorials/gui-apps)

```bash
git clone https://github.com/Moosa0320/niit-os-simulator.git
cd niit-os-simulator
make graphics
./niit-os-gui
```

On Windows, double-click **Start Simulator.bat** from the project folder after installing the build dependencies in your default WSL distribution. The launcher builds the graphics target when needed and opens the app. Run `wsl -l -v` to see your installed distributions.

- Open a module from either the overview cards, the left menu or **F1–F6**. Use **Run module** to repeat it.
- In **CPU scheduling**, click the quantum field, edit the value, and click **Run module**. The supplied demo uses `3`.
- In **Disk scheduling**, use the four tabs or keys **1–4** to change the plotted policy.
- Scroll over the results, use **Page Up / Page Down**, or jump with **Home / End**. **Esc** closes the app.
- In **Automation**, click **Run all checks**. The app reports the native Linux log directory it created under `/tmp`.

<details>
<summary>Build with a standalone Raylib SDK</summary>

If Raylib is installed outside the paths known to `pkg-config`, pass the include and linker arguments directly. For the official Linux desktop static build, replace `/path/to/raylib` with the extracted SDK directory.

```bash
make graphics RAYLIB_FLAGS='-I/path/to/raylib/include /path/to/raylib/lib/libraylib.a -lGL -lX11 -ldl -lrt -lm'
```

</details>

## Run from a terminal

```bash
make
./niit-os
bash run_all.sh
cat logs/summary.txt
```

The console menu uses **1** for disk, **3** for CPU, **4** for threads, **5** for deadlock, **6** for memory and **0** to exit. `run_all.sh` runs every console module with RR quantum `3`. For the shell permission exercise, run from Linux storage or pass a Linux log directory when the project lives on a mounted Windows drive.

```bash
bash run_all.sh jobs.txt "$HOME/niit-os-logs"
```

## Use your own workload

Copy the five input files into a directory, edit them, and pass the path to `jobs.txt`. The app finds the companion files in that same directory.

```bash
./niit-os-gui /path/to/workload/jobs.txt
./niit-os /path/to/workload/jobs.txt
```

| File | Format |
| --- | --- |
| `jobs.txt` | First line gives the final disk track, initial head and `up` or `down`. Each job line gives PID, arrival, burst, priority, memory in KB and disk track. Tracks start at zero. |
| `memory.txt` | Positive partition sizes in KB, in address order. |
| `threads.txt` | Submitters, dispatchers and capacity; readers and writers; counter threads and increments. Each group is on its own line. The process-table demo uses one writer. |
| `banker.txt` | Total A/B/C resources, available resources and process count. Next come the PID, allocation and maximum demand rows, followed by PID and request rows. |
| `detection.txt` | Same header as `banker.txt`. Process rows give PID, allocation and outstanding request. |

## Sample results

| Check | Result on the supplied workload |
| --- | --- |
| Lowest average CPU waiting time | SJF, `10.17` time units |
| Lowest disk head movement | LOOK, `299` tracks |
| Spooler | `6` jobs dispatched exactly once |
| Protected counter | `400,000` increments |
| Deadlock recovery | Terminates P1 and clears the deadlock |
| Largest final hole | Next Fit, `300 KB` |

The six scheduler comparisons, zombie check, bounded buffer shutdown, Banker decisions, recovery sequence, memory maps and seek distances are reproduced by `run_all.sh`. The alternate cases covered equal disk tracks, a downward sweep, CPU idle intervals, a one-slot spooler, two-victim recovery and invalid input.

## Project layout

| Path | Contents |
| --- | --- |
| `main.cpp` | Shared algorithms, POSIX demos, console menu and Raylib drawing code. `USE_RAYLIB` selects the graphical entry point. |
| `Makefile` | Console and desktop builds from the same source. |
| `run_all.sh` | Redirected runs, sorted summary, `ps` / `kill` demonstration and log modes. |
| `Start Simulator.bat` | Windows launcher for the desktop app through WSL. |
| `screenshots/` | Desktop views and lab output captures. |
| [NIIT-OS-Lab-Report.pdf](NIIT-OS-Lab-Report.pdf) | Technical report with design diagrams, test evidence and implementation notes. |

All subsystems stay in one C++ source file to follow the lab’s single-file instruction. The CPU model counts direct switches between distinct jobs. Next Fit resumes at the tail of the most recent allocation. The unprotected counter uses separate atomic loads and stores so the increment can lose updates without a C++ data race on storage. Real child exit codes limit job IDs in the fork demonstration to 0–255.

## More views

| CPU scheduling | Disk scheduling |
| --- | --- |
| ![Scheduler waiting-time chart and process results](screenshots/desktop-cpu.png) | ![LOOK disk head-movement plot and seek table](screenshots/desktop-disk.png) |

[Threads](screenshots/desktop-threads.png) · [Deadlock](screenshots/desktop-deadlock.png) · [Memory](screenshots/desktop-memory.png) · [Automation](screenshots/desktop-automation.png)
