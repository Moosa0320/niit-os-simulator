# NIIT-OS Simulator

CS325L Operating Systems Lab · NASTP Institute of Information Technology

## Build and run

Use Ubuntu or WSL with `g++`, `make`, Bash and `ps`. For the `chmod` exercise in WSL, extract the ZIP into your Linux home directory so the filesystem preserves Linux permission bits.

```bash
make
./niit-os
bash run_all.sh
```

Use menu option **3** for CPU scheduling (sample quantum **3**), **4** for threads, **5** for deadlock and **6** for memory. Option **1** runs the disk tables. The script runs all five options and writes its output under `logs/`. `logs/summary.txt` sorts the six average waiting times.

The optional Raylib build uses `pkg-config` to find an installed Raylib. In a desktop session or WSLg, run the commands below, select option **2** and press **1–4** or click the buttons to change algorithms. Escape closes the graph.

```bash
make graphics
./niit-os-gui
```

For a standalone Raylib SDK, `make graphics RAYLIB_FLAGS='-I/path/include /path/lib/libraylib.a -lGL -lX11 -ldl -lrt -lm'` accepts the include and linker flags directly.

## Inputs

For another workload, copy the input files into its directory and run `./niit-os /path/to/jobs.txt`. Files for the other modules are read from the same directory as the jobs file.

| File | Format |
| --- | --- |
| `jobs.txt` | First line gives the last disk track, initial head and `up` or `down`. Track numbering starts at zero. Every other line gives PID, arrival, burst, priority, memory in KB and disk track. |
| `memory.txt` | Positive partition sizes in KB, listed in address order. |
| `threads.txt` | Submitters, dispatchers and buffer capacity on line one. Readers and writers on line two. Counter threads and increments per thread on line three. The reader-writer demo uses one writer. |
| `banker.txt` | Total resources, available resources and process count on the first three lines. Process rows give PID, allocation and maximum demand. Each remaining row is a PID followed by a request. Resource vectors are in A/B/C order. |
| `detection.txt` | Same header as `banker.txt`. Process rows give PID, allocation and outstanding request. |

## Conventions

- All lab modules are in one `main.cpp`, grouped by subsystem. The Makefile builds both entry points from it.
- The CPU counts direct switches between distinct jobs. Round Robin queues new arrivals before requeuing an expired slice. Fork demonstrations require numeric job IDs from 0 to 255 because the child returns its job ID through its exit status.
- Next Fit resumes at the unused tail of the last successful partition and wraps around the list. SCAN and C-SCAN visit the disk boundary. C-SCAN wraps when requests remain on the other side and counts the jump.
- In the counter demo, the first run uses separate atomic load/store instructions with no lock around the increment. The second run uses a mutex around the whole increment. The unprotected result can vary across runs.
