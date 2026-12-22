#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <numeric>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <pthread.h>
#include <semaphore.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef USE_RAYLIB
#include <future>
#include <raylib.h>
#endif

struct Job {
    int pid;
    int arrival;
    int burst;
    int priority;
    int memory;
    int track;
};

struct Disk {
    int lastTrack;
    int head;
    std::string direction;
};

struct Stop {
    int track;
    std::string label;
    int distance;
};

struct Result {
    std::string name;
    std::vector<Stop> stops;
    long long total = 0;

    void moveTo(int track, const std::string& label, int& head) {
        int distance = std::abs(track - head);
        stops.push_back({track, label, distance});
        total += distance;
        head = track;
    }
};

bool readJobs(const std::string& path, Disk& disk, std::vector<Job>& jobs) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "Cannot open " << path << '\n';
        return false;
    }

    // First line: last track, starting head, direction. The first track is 0.
    std::string line, extra;
    std::getline(file, line);
    std::istringstream settings(line);
    if (!(settings >> disk.lastTrack >> disk.head >> disk.direction) ||
        (settings >> extra) || disk.lastTrack < 1 || disk.head < 0 ||
        disk.head > disk.lastTrack || (disk.direction != "up" && disk.direction != "down")) {
        std::cerr << "Invalid disk settings on line 1. Use: last_track head up/down\n";
        return false;
    }

    int lineNumber = 1;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;

        // Job row: PID, arrival, burst, priority, memory in KB, disk track.
        std::istringstream row(line);
        char prefix;
        Job job;
        if (!(row >> prefix >> job.pid >> job.arrival >> job.burst >> job.priority
                  >> job.memory >> job.track) || (row >> extra) || prefix != 'P' ||
            job.pid < 0 || job.arrival < 0 || job.burst <= 0 || job.priority < 0 ||
            job.memory <= 0 || job.track < 0 || job.track > disk.lastTrack) {
            std::cerr << "Invalid job on line " << lineNumber << '\n';
            return false;
        }
        jobs.push_back(job);
    }

    if (file.bad() || jobs.empty()) {
        std::cerr << "Expected at least one readable job in " << path << '\n';
        return false;
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) {
        return a.pid < b.pid;
    });
    for (std::size_t i = 1; i < jobs.size(); ++i) {
        if (jobs[i - 1].pid == jobs[i].pid) {
            std::cerr << "Duplicate PID P" << jobs[i].pid << '\n';
            return false;
        }
    }
    return true;
}

void serveJobs(Result& result, const std::vector<Job>& jobs, int& head) {
    for (const Job& job : jobs) {
        result.moveTo(job.track, "P" + std::to_string(job.pid), head);
    }
}

void sortByTrack(std::vector<Job>& jobs, bool movingUp) {
    std::sort(jobs.begin(), jobs.end(), [movingUp](const Job& a, const Job& b) {
        if (a.track == b.track) return a.pid < b.pid;
        return movingUp ? a.track < b.track : a.track > b.track;
    });
}

std::vector<Result> scheduleDisk(const Disk& disk, const std::vector<Job>& jobs) {
    bool movingUp = disk.direction == "up";
    std::vector<Job> ahead, behind;
    for (const Job& job : jobs) {
        if ((movingUp && job.track >= disk.head) || (!movingUp && job.track <= disk.head)) {
            ahead.push_back(job);
        } else {
            behind.push_back(job);
        }
    }

    sortByTrack(ahead, movingUp);
    sortByTrack(behind, movingUp);

    int head = disk.head;
    Result fcfs{"FCFS", {}};
    serveJobs(fcfs, jobs, head);

    // The other three start with the same sweep in the initial direction.
    head = disk.head;
    Result look{"LOOK", {}};
    serveJobs(look, ahead, head);
    Result scan = look;
    Result cscan = look;
    scan.name = "SCAN";
    cscan.name = "C-SCAN";

    int edge = movingUp ? disk.lastTrack : 0;
    int otherEdge = movingUp ? 0 : disk.lastTrack;
    int cscanHead = head;
    cscan.moveTo(edge, "End of disk", cscanHead);
    if (!behind.empty()) {
        cscan.moveTo(otherEdge, "Wrap", cscanHead);
        serveJobs(cscan, behind, cscanHead);
    }

    // SCAN and LOOK reverse direction. Equal tracks still use smaller PID first.
    sortByTrack(behind, !movingUp);
    int scanHead = head;
    scan.moveTo(edge, "End of disk", scanHead);
    serveJobs(scan, behind, scanHead);
    serveJobs(look, behind, head);

    return {fcfs, scan, cscan, look};
}

const Result& bestResult(const std::vector<Result>& results) {
    return *std::min_element(results.begin(), results.end(), [](const Result& a, const Result& b) {
        return a.total < b.total;
    });
}

void writeDiskTable(std::ostream& out, const Result& result) {
    out << result.name << '\n' << std::left
        << std::setw(16) << "Stop" << std::setw(12) << "Track" << "Seek\n";
    for (const Stop& stop : result.stops) {
        out << std::setw(16) << stop.label << std::setw(12) << stop.track << stop.distance << '\n';
    }
    out << "Total head movement: " << result.total << " tracks\n";
}

void printResults(const Disk& disk, const std::vector<Result>& results) {
    std::cout << "\nTracks 0-" << disk.lastTrack << " | Head at " << disk.head
              << " | Direction " << disk.direction << '\n';
    for (const Result& result : results) {
        std::cout << '\n';
        writeDiskTable(std::cout, result);
    }

    std::cout << "\nComparison\n";
    for (const Result& result : results) {
        std::cout << std::setw(10) << result.name << result.total << " tracks\n";
    }
    const Result& best = bestResult(results);
    std::cout << "Recommendation: " << best.name << " has the lowest head movement ("
              << best.total << " tracks).\n";
}

// CPU scheduling uses simulated time. The fork demonstration uses real processes.
enum class State { New, Ready, Running, Terminated };

class PCB {
public:
    explicit PCB(const Job& job) : job(job), remaining(job.burst) {}

    Job job;
    long long remaining;
    State state = State::New;
    long long completion = 0;
    long long turnaround = 0;
    long long waiting = 0;
};

struct Slice {
    int pid;
    long long start;
    long long end;
};

struct Schedule {
    std::vector<PCB> processes;
    std::vector<Slice> gantt;
    long long time = 0;
    int switches = 0;

    explicit Schedule(const std::vector<Job>& jobs) {
        for (const Job& job : jobs) processes.emplace_back(job);
    }

    void markArrivals() {
        for (PCB& process : processes) {
            if (process.state == State::New && process.job.arrival <= time) {
                process.state = State::Ready;
            }
        }
    }

    void addSlice(int pid, long long duration) {
        if (!gantt.empty() && gantt.back().pid == pid) {
            gantt.back().end += duration;
        } else {
            if (!gantt.empty() && gantt.back().pid >= 0 && pid >= 0) ++switches;
            gantt.push_back({pid, time, time + duration});
        }
        time += duration;
    }

    bool run(PCB& process, long long duration) {
        process.state = State::Running;
        addSlice(process.job.pid, duration);
        process.remaining -= duration;
        if (process.remaining != 0) {
            process.state = State::Ready;
            return false;
        }
        process.state = State::Terminated;
        process.completion = time;
        process.turnaround = time - process.job.arrival;
        process.waiting = process.turnaround - process.job.burst;
        return true;
    }
};

class Scheduler {
public:
    virtual ~Scheduler() = default;
    virtual std::string name() const = 0;
    virtual Schedule run(const std::vector<Job>& jobs) const = 0;
};

enum class Policy { FCFS, SJF, Priority, LJF, LRTF };

class OrderedScheduler : public Scheduler {
public:
    explicit OrderedScheduler(Policy policy) : policy(policy) {}

    std::string name() const override {
        switch (policy) {
            case Policy::FCFS: return "FCFS";
            case Policy::SJF: return "SJF";
            case Policy::Priority: return "Priority";
            case Policy::LJF: return "LJF";
            case Policy::LRTF: return "LRTF";
        }
        return "";
    }

    Schedule run(const std::vector<Job>& jobs) const override {
        Schedule result(jobs);
        std::size_t finished = 0;
        while (finished < jobs.size()) {
            result.markArrivals();
            PCB* chosen = nullptr;
            long long nextArrival = -1;
            for (PCB& process : result.processes) {
                if (process.state == State::New &&
                    (nextArrival < 0 || process.job.arrival < nextArrival)) {
                    nextArrival = process.job.arrival;
                }
                if (process.state == State::Ready &&
                    (!chosen || rank(process) < rank(*chosen))) {
                    chosen = &process;
                }
            }
            // The PCB list is in PID order, so equal ranks keep the smaller PID.
            if (!chosen) {
                result.addSlice(-1, nextArrival - result.time);
                continue;
            }
            long long duration = chosen->remaining;
            if (policy == Policy::LRTF) duration = 1;
            if (policy == Policy::Priority && nextArrival >= 0) {
                duration = std::min(duration, nextArrival - result.time);
            }
            if (result.run(*chosen, duration)) ++finished;
        }
        return result;
    }

private:
    Policy policy;

    long long rank(const PCB& process) const {
        switch (policy) {
            case Policy::FCFS: return process.job.arrival;
            case Policy::SJF: return process.job.burst;
            case Policy::Priority: return process.job.priority;
            case Policy::LJF: return -static_cast<long long>(process.job.burst);
            case Policy::LRTF: return -process.remaining;
        }
        return 0;
    }
};

class RoundRobin : public Scheduler {
public:
    explicit RoundRobin(int quantum) : quantum(quantum) {}
    std::string name() const override { return "RR (q=" + std::to_string(quantum) + ")"; }

    Schedule run(const std::vector<Job>& jobs) const override {
        Schedule result(jobs);
        std::vector<std::size_t> arrivals(jobs.size());
        std::iota(arrivals.begin(), arrivals.end(), 0);
        std::stable_sort(arrivals.begin(), arrivals.end(), [&](std::size_t a, std::size_t b) {
            return jobs[a].arrival < jobs[b].arrival;
        });

        std::queue<std::size_t> ready;
        std::size_t next = 0;
        auto enqueueArrivals = [&] {
            while (next < arrivals.size() && jobs[arrivals[next]].arrival <= result.time) {
                result.processes[arrivals[next]].state = State::Ready;
                ready.push(arrivals[next++]);
            }
        };

        while (next < arrivals.size() || !ready.empty()) {
            if (ready.empty() && result.time < jobs[arrivals[next]].arrival) {
                result.addSlice(-1, jobs[arrivals[next]].arrival - result.time);
            }
            enqueueArrivals();
            std::size_t index = ready.front();
            ready.pop();
            PCB& process = result.processes[index];
            bool finished = result.run(process, std::min<long long>(quantum, process.remaining));
            // Jobs arriving at the end of a time slice join before the old job returns.
            enqueueArrivals();
            if (!finished) ready.push(index);
        }
        return result;
    }

private:
    int quantum;
};

std::string wallTime() {
    auto now = std::chrono::system_clock::now();
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count() % 1000;
    std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
    localtime_r(&seconds, &local);
    std::ostringstream text;
    text << std::put_time(&local, "%H:%M:%S") << '.' << std::setfill('0')
         << std::setw(3) << milliseconds;
    return text.str();
}

void demonstrateChildren(const std::vector<Job>& jobs) {
    for (const Job& job : jobs) {
        if (job.pid > 255) throw std::runtime_error("The fork demo requires PIDs from 0 to 255.");
    }
    std::cout << "\nReal child processes\n" << std::left << std::setw(8) << "Job"
              << std::setw(12) << "OS PID" << std::setw(12) << "Exit status" << "Reaped at\n";
    std::string childPids;
    for (const Job& job : jobs) {
        pid_t child = fork();
        if (child < 0) throw std::system_error(errno, std::generic_category(), "fork");
        if (child == 0) _exit(job.pid);

        int status;
        pid_t reaped;
        do {
            reaped = waitpid(child, &status, 0);
        } while (reaped < 0 && errno == EINTR);
        if (reaped < 0) throw std::system_error(errno, std::generic_category(), "waitpid");
        if (!WIFEXITED(status) || WEXITSTATUS(status) != job.pid) {
            throw std::runtime_error("Child did not return the expected exit status.");
        }
        std::cout << std::setw(8) << ("P" + std::to_string(job.pid)) << std::setw(12) << child
                  << std::setw(12) << WEXITSTATUS(status) << wallTime() << '\n';
        if (!childPids.empty()) childPids += ',';
        childPids += std::to_string(child);
    }

    std::cout << "Checking the reaped PIDs with ps...\n" << std::flush;
    int checked = std::system(("COLUMNS=120 LINES=40 ps -o pid=,stat= -p " + childPids + " </dev/null").c_str());
    if (checked >= 0 && WIFEXITED(checked) && WEXITSTATUS(checked) == 1) {
        std::cout << "ps returned no child rows. All children were reaped.\n";
    } else {
        throw std::runtime_error("ps could not confirm that the child PIDs were gone.");
    }
}

struct Metric {
    std::string label;
    double value;
};

std::vector<Metric> runCpu(const std::vector<Job>& jobs, int quantum) {
    demonstrateChildren(jobs);
    OrderedScheduler fcfs(Policy::FCFS), sjf(Policy::SJF), priority(Policy::Priority);
    OrderedScheduler ljf(Policy::LJF), lrtf(Policy::LRTF);
    RoundRobin rr(quantum);
    const Scheduler* algorithms[] = {&fcfs, &sjf, &priority, &rr, &ljf, &lrtf};
    struct Row { std::string name; double turnaround; double waiting; int switches; };
    std::vector<Row> comparison;

    std::cout << std::fixed << std::setprecision(2);
    for (const Scheduler* scheduler : algorithms) {
        Schedule result = scheduler->run(jobs);
        std::cout << '\n' << scheduler->name() << "\nGantt: ";
        for (const Slice& slice : result.gantt) {
            std::cout << '[' << slice.start << '-'
                      << slice.end << ' ' << (slice.pid < 0 ? "idle" : "P" + std::to_string(slice.pid))
                      << "] ";
        }
        std::cout << '\n' << std::setw(9) << "PID" << std::setw(9) << "CT"
                  << std::setw(9) << "TAT" << "WT\n";
        long long totalTat = 0, totalWt = 0;
        for (const PCB& process : result.processes) {
            std::cout << std::setw(9) << ("P" + std::to_string(process.job.pid))
                      << std::setw(9) << process.completion << std::setw(9) << process.turnaround
                      << process.waiting << '\n';
            totalTat += process.turnaround;
            totalWt += process.waiting;
        }
        Row row{scheduler->name(), static_cast<double>(totalTat) / jobs.size(),
                static_cast<double>(totalWt) / jobs.size(), result.switches};
        comparison.push_back(row);
        std::cout << "Average Turnaround Time: " << row.turnaround
                  << "\nAverage Waiting Time: " << row.waiting << " | " << row.name
                  << "\nContext switches: " << row.switches << '\n';
    }

    std::cout << "\nCPU comparison\n" << std::setw(16) << "Algorithm" << std::setw(12) << "Avg TAT"
              << std::setw(12) << "Avg WT" << "Switches\n";
    std::vector<Metric> averageWaiting;
    for (const Row& row : comparison) {
        std::cout << std::setw(16) << row.name << std::setw(12) << row.turnaround
                  << std::setw(12) << row.waiting << row.switches << '\n';
        averageWaiting.push_back({row.name, row.waiting});
    }
    auto best = std::min_element(comparison.begin(), comparison.end(), [](const Row& a, const Row& b) {
        return a.waiting < b.waiting;
    });
    std::cout << "Recommendation: " << best->name << " has the lowest average waiting time ("
              << best->waiting << ").\n"
              << "Starvation risk with continuing arrivals: SJF, Priority, LJF and LRTF.\n"
              << "Switch count includes direct changes from one job to another.\n";
    return averageWaiting;
}

// A partition fills from left to right. Its unused tail stays a free hole.
struct Partition {
    int free;
    std::vector<Job> residents;
};

std::vector<Partition> readPartitions(const std::string& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot open " + path);
    std::vector<Partition> partitions;
    file >> std::ws;
    while (file.peek() != EOF) {
        int size;
        if (!(file >> size) || size <= 0) {
            throw std::runtime_error("Partition sizes must be positive in " + path);
        }
        partitions.push_back({size, {}});
        file >> std::ws;
    }
    if (file.bad() || partitions.empty()) {
        throw std::runtime_error("Expected positive partition sizes in " + path);
    }
    return partitions;
}

void printMemoryMap(const std::vector<Partition>& partitions) {
    std::cout << std::left << std::setw(14) << "Partition" << std::setw(32) << "Allocated (KB)"
              << "Free (KB)\n";
    for (std::size_t i = 0; i < partitions.size(); ++i) {
        const Partition& partition = partitions[i];
        std::ostringstream residents;
        for (const Job& job : partition.residents) residents << 'P' << job.pid << '=' << job.memory << ' ';
        std::cout << std::setw(14) << i + 1 << std::setw(32) << residents.str()
                  << partition.free << '\n';
    }
    std::cout << "Holes (KB):";
    for (std::size_t i = 0; i < partitions.size(); ++i) {
        if (partitions[i].free > 0) std::cout << " #" << i + 1 << '=' << partitions[i].free;
    }
    std::cout << '\n';
}

std::vector<Metric> runMemory(const std::vector<Job>& jobs, const std::string& path) {
    const std::vector<Partition> original = readPartitions(path);
    std::vector<Metric> largestHoles;
    for (const std::string method : {"Best Fit", "Worst Fit", "Next Fit"}) {
        std::vector<Partition> partitions = original;
        std::vector<int> unallocated;
        std::size_t cursor = 0;
        std::cout << '\n' << method << '\n';
        for (const Job& job : jobs) {
            std::size_t chosen = partitions.size();
            long long totalFree = 0;
            for (std::size_t offset = 0; offset < partitions.size(); ++offset) {
                std::size_t index = (cursor + offset) % partitions.size();
                int hole = partitions[index].free;
                totalFree += hole;
                if (hole < job.memory) continue;

                if (chosen == partitions.size() ||
                    (method == "Best Fit" && hole < partitions[chosen].free) ||
                    (method == "Worst Fit" && hole > partitions[chosen].free)) {
                    chosen = index;
                }
                if (method == "Next Fit") break;
            }
            std::cout << "P" << job.pid << " (" << job.memory << " KB): ";
            if (chosen == partitions.size()) {
                unallocated.push_back(job.pid);
                std::cout << (totalFree >= job.memory ? "external fragmentation" : "insufficient total memory")
                          << " (" << totalFree << " KB free)\n";
            } else {
                partitions[chosen].free -= job.memory;
                partitions[chosen].residents.push_back(job);
                if (method == "Next Fit") cursor = chosen;
                std::cout << "partition " << chosen + 1 << '\n';
            }
            printMemoryMap(partitions);
        }
        std::cout << "Unallocated:";
        if (unallocated.empty()) std::cout << " none";
        for (int pid : unallocated) std::cout << " P" << pid;
        long long totalFree = 0;
        int largest = 0;
        for (const Partition& partition : partitions) {
            totalFree += partition.free;
            largest = std::max(largest, partition.free);
        }
        std::cout << "\nTotal free: " << totalFree << " KB | Largest hole: " << largest << " KB\n";
        largestHoles.push_back({method, static_cast<double>(largest)});
    }
    return largestHoles;
}

// The two deadlock exercises use the same work-vector scan.
using Resources = std::array<int, 3>;

struct ResourceProcess {
    int pid;
    Resources held;
    Resources pending;  // Remaining maximum claim in Banker, current request in detection.
    bool terminated = false;
};

struct ResourceState {
    Resources available;
    std::vector<ResourceProcess> processes;
};

struct ResourceRequest { int pid; Resources units; };

bool readResources(std::istream& input, Resources& units) {
    for (int& amount : units) {
        if (!(input >> amount) || amount < 0) return false;
    }
    return true;
}

bool readPid(std::istream& input, int& pid) {
    char prefix;
    return (input >> prefix >> pid) && prefix == 'P' && pid >= 0;
}

bool fits(const Resources& left, const Resources& right) {
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (left[i] > right[i]) return false;
    }
    return true;
}

void addResources(Resources& left, const Resources& right) {
    for (std::size_t i = 0; i < left.size(); ++i) left[i] += right[i];
}

void subtractResources(Resources& left, const Resources& right) {
    for (std::size_t i = 0; i < left.size(); ++i) left[i] -= right[i];
}

std::string resourceText(const Resources& units) {
    return "(" + std::to_string(units[0]) + "," + std::to_string(units[1]) + "," +
           std::to_string(units[2]) + ")";
}

ResourceState readResourceState(std::istream& input, bool banker, const std::string& path) {
    Resources total;
    ResourceState state;
    int count;
    if (!readResources(input, total) || !readResources(input, state.available) ||
        !(input >> count) || count <= 0 || !fits(state.available, total)) {
        throw std::runtime_error("Invalid resource-state header in " + path);
    }
    Resources remaining = total;
    subtractResources(remaining, state.available);
    for (int i = 0; i < count; ++i) {
        ResourceProcess process;
        if (!readPid(input, process.pid) || !readResources(input, process.held) ||
            !readResources(input, process.pending) || !fits(process.held, remaining) ||
            !fits(process.pending, total) || (banker && !fits(process.held, process.pending))) {
            throw std::runtime_error("Invalid resource-state process row in " + path);
        }
        subtractResources(remaining, process.held);
        if (banker) subtractResources(process.pending, process.held);
        state.processes.push_back(process);
    }
    if (remaining != Resources{0, 0, 0}) {
        throw std::runtime_error("Available plus allocated must match total in " + path);
    }
    std::sort(state.processes.begin(), state.processes.end(), [](const auto& a, const auto& b) {
        return a.pid < b.pid;
    });
    for (std::size_t i = 1; i < state.processes.size(); ++i) {
        if (state.processes[i - 1].pid == state.processes[i].pid) {
            throw std::runtime_error("Duplicate PID in " + path);
        }
    }
    return state;
}

struct Completion {
    std::vector<int> sequence;
    std::vector<int> blocked;
};

Completion checkCompletion(const ResourceState& state, bool detection) {
    Resources work = state.available;
    std::vector<bool> finished(state.processes.size(), false);
    Completion result;
    for (std::size_t i = 0; i < state.processes.size(); ++i) {
        const ResourceProcess& process = state.processes[i];
        finished[i] = process.terminated || (detection && process.held == Resources{0, 0, 0});
    }
    bool progress;
    do {
        progress = false;
        for (std::size_t i = 0; i < state.processes.size(); ++i) {
            const ResourceProcess& process = state.processes[i];
            if (!finished[i] && fits(process.pending, work)) {
                addResources(work, process.held);
                result.sequence.push_back(process.pid);
                finished[i] = true;
                progress = true;
            }
        }
    } while (progress);

    for (std::size_t i = 0; i < state.processes.size(); ++i) {
        if (!finished[i]) result.blocked.push_back(state.processes[i].pid);
    }
    return result;
}

void printPids(const std::string& label, const std::vector<int>& pids) {
    std::cout << label;
    if (pids.empty()) std::cout << " none";
    for (int pid : pids) std::cout << " P" << pid;
    std::cout << '\n';
}

void printResources(const ResourceState& state, const std::string& pendingLabel) {
    std::cout << "Available (A,B,C): " << resourceText(state.available) << '\n'
              << std::left << std::setw(10) << "PID" << std::setw(14) << "Allocation" << pendingLabel << '\n';
    for (const ResourceProcess& process : state.processes) {
        std::cout << std::setw(10) << ("P" + std::to_string(process.pid))
                  << std::setw(14) << resourceText(process.held)
                  << (process.terminated ? "terminated" : resourceText(process.pending)) << '\n';
    }
}

void runBanker(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot open " + path);
    ResourceState state = readResourceState(input, true, path);
    std::vector<ResourceRequest> requests;
    input >> std::ws;
    while (input.peek() != EOF) {
        ResourceRequest request;
        if (!readPid(input, request.pid) || !readResources(input, request.units) ||
            std::none_of(state.processes.begin(), state.processes.end(), [&](const auto& process) {
                return process.pid == request.pid;
            })) {
            throw std::runtime_error("Invalid Banker request in " + path);
        }
        requests.push_back(request);
        input >> std::ws;
    }
    if (input.bad()) throw std::runtime_error("Could not read " + path);

    std::cout << "\nBanker's avoidance\n";
    printResources(state, "Need");
    const Completion initial = checkCompletion(state, false);
    if (initial.blocked.empty()) printPids("Initial safe sequence:", initial.sequence);
    else printPids("Initial state unsafe. Unfinished:", initial.blocked);

    for (const ResourceRequest& request : requests) {
        ResourceState trial = state;
        auto target = std::find_if(trial.processes.begin(), trial.processes.end(), [&](const auto& process) {
            return process.pid == request.pid;
        });
        std::cout << 'P' << request.pid << ' ' << resourceText(request.units) << ": ";
        if (!fits(request.units, target->pending)) {
            std::cout << "DENIED - exceeds need " << resourceText(target->pending) << '\n';
            continue;
        }
        if (!fits(request.units, trial.available)) {
            std::cout << "DENIED - resources not available " << resourceText(trial.available) << '\n';
            continue;
        }
        subtractResources(trial.available, request.units);
        subtractResources(target->pending, request.units);
        addResources(target->held, request.units);
        Completion after = checkCompletion(trial, false);
        if (after.blocked.empty()) {
            state = trial;
            std::cout << "GRANTED. Available " << resourceText(state.available) << '\n';
            printPids("New safe sequence:", after.sequence);
        } else {
            std::cout << "DENIED - leaves system unsafe\n";
            printPids("Unfinished in trial:", after.blocked);
        }
    }
}

void runDetection(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot open " + path);
    ResourceState state = readResourceState(input, false, path);
    std::string extra;
    if (input >> extra || input.bad()) throw std::runtime_error("Unexpected data in " + path);

    std::cout << "\nDeadlock detection and recovery\n";
    printResources(state, "Request");
    Completion check = checkCompletion(state, true);
    printPids("Initially deadlocked:", check.blocked);
    std::vector<int> victims;
    while (!check.blocked.empty()) {
        ResourceProcess* victim = nullptr;
        long long lowestCost = 0;
        for (ResourceProcess& process : state.processes) {
            if (!std::binary_search(check.blocked.begin(), check.blocked.end(), process.pid)) continue;
            long long cost = std::accumulate(process.held.begin(), process.held.end(), 0LL);
            if (!victim || cost < lowestCost) {
                victim = &process;
                lowestCost = cost;
            }
        }
        std::cout << "Terminate P" << victim->pid << " | cost " << lowestCost
                  << " | release " << resourceText(victim->held) << '\n';
        victims.push_back(victim->pid);
        addResources(state.available, victim->held);
        victim->held = {0, 0, 0};
        victim->terminated = true;
        printResources(state, "Request");
        check = checkCompletion(state, true);
        printPids("Still deadlocked:", check.blocked);
    }
    printPids("Victim order:", victims);
    printPids("Final completion sequence:", checkCompletion(state, false).sequence);
}

// Threads wait at a start gate until every pthread has been created.
class ThreadGroup {
public:
    void run(std::vector<std::function<void()>> tasks) {
        std::vector<pthread_t> threads(tasks.size());
        std::vector<StartInfo> arguments(tasks.size());
        std::size_t started = 0;
        int error = 0;
        for (; started < tasks.size(); ++started) {
            arguments[started] = {this, &tasks[started]};
            error = pthread_create(&threads[started], nullptr, start, &arguments[started]);
            if (error) break;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            abort = error != 0;
            open = true;
        }
        gate.notify_all();
        for (std::size_t i = 0; i < started; ++i) pthread_join(threads[i], nullptr);
        if (error) throw std::system_error(error, std::generic_category(), "pthread_create");
    }

private:
    struct StartInfo { ThreadGroup* group; std::function<void()>* task; };
    std::mutex mutex;
    std::condition_variable gate;
    bool open = false;
    bool abort = false;

    static void* start(void* raw) {
        auto& info = *static_cast<StartInfo*>(raw);
        auto& group = *info.group;
        {
            std::unique_lock<std::mutex> lock(group.mutex);
            group.gate.wait(lock, [&] { return group.open; });
            if (group.abort) return nullptr;
        }
        (*info.task)();
        return nullptr;
    }
};

class Semaphore {
public:
    explicit Semaphore(unsigned int initial) {
        if (sem_init(&count, 0, initial) != 0) {
            throw std::system_error(errno, std::generic_category(), "sem_init");
        }
    }
    ~Semaphore() { sem_destroy(&count); }
    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;

    void wait() {
        while (sem_wait(&count) == -1) {
            if (errno != EINTR) std::abort();
        }
    }
    void post() {
        if (sem_post(&count) != 0) std::abort();
    }

private:
    sem_t count;
};

struct ThreadSettings {
    int producers, dispatchers, capacity;
    int readers, writers;
    int counters, increments;
};

ThreadSettings readThreadSettings(const std::string& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot open " + path);
    ThreadSettings settings;
    std::string extra;
    if (!(file >> settings.producers >> settings.dispatchers >> settings.capacity
               >> settings.readers >> settings.writers >> settings.counters >> settings.increments) ||
        (file >> extra) || settings.producers <= 0 || settings.dispatchers <= 0 ||
        settings.capacity <= 0 || settings.readers <= 0 || settings.writers != 1 ||
        settings.counters <= 0 || settings.increments <= 0) {
        throw std::runtime_error("Invalid thread settings in " + path + ". Exactly one writer is supported.");
    }
    return settings;
}

void runSpooler(const std::vector<Job>& jobs, const ThreadSettings& settings) {
    std::cout << "\nProducer-consumer | capacity " << settings.capacity << '\n';
    Semaphore empty(settings.capacity), full(0);
    std::mutex lock;
    // A ring buffer holds indices into jobs. A value of -1 is a stop message.
    std::vector<long long> buffer(settings.capacity);
    std::vector<int> dispatched(jobs.size(), 0);
    std::size_t writeIndex = 0, readIndex = 0;
    int remainingProducers = settings.producers;
    std::vector<std::function<void()>> tasks;

    auto submit = [&](long long index, int producer) {
        empty.wait();
        {
            std::lock_guard<std::mutex> access(lock);
            buffer[writeIndex] = index;
            writeIndex = (writeIndex + 1) % buffer.size();
            if (index >= 0) std::cout << "Submitter " << producer << " queued P" << jobs[index].pid << '\n';
        }
        full.post();
    };

    for (int id = 0; id < settings.producers; ++id) {
        tasks.push_back([&, id] {
            for (std::size_t i = id; i < jobs.size(); i += settings.producers) submit(i, id + 1);
            bool last;
            {
                std::lock_guard<std::mutex> access(lock);
                last = --remainingProducers == 0;
            }
            // Only the last producer sends one stop message per dispatcher.
            if (last) {
                for (int i = 0; i < settings.dispatchers; ++i) submit(-1, id + 1);
            }
        });
    }

    for (int id = 0; id < settings.dispatchers; ++id) {
        tasks.push_back([&, id] {
            while (true) {
                full.wait();
                long long index;
                {
                    std::lock_guard<std::mutex> access(lock);
                    index = buffer[readIndex];
                    readIndex = (readIndex + 1) % buffer.size();
                    if (index >= 0) {
                        ++dispatched[index];
                        std::cout << "Dispatcher " << id + 1 << " removed P" << jobs[index].pid << '\n';
                    }
                }
                empty.post();
                if (index < 0) return;
            }
        });
    }

    ThreadGroup().run(tasks);
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        if (dispatched[i] != 1) throw std::runtime_error("Spooler lost or duplicated a job.");
    }
    std::cout << "Dispatch check: " << jobs.size() << " jobs, each dispatched once. All threads joined.\n";
}

void runProcessTable(const std::vector<Job>& jobs, const ThreadSettings& settings) {
    std::cout << "\nReader-writer | writer preference\n";
    std::vector<State> table(jobs.size(), State::New);
    std::mutex lock, logLock;
    std::condition_variable changed;
    int reading = 0, waitingWriters = 0;
    bool writing = false;
    std::vector<std::function<void()>> tasks;
    auto log = [&](const std::string& message) {
        std::lock_guard<std::mutex> access(logLock);
        std::cout << '[' << wallTime() << "] " << message << '\n';
    };

    for (int id = 1; id <= settings.readers; ++id) {
        tasks.push_back([&, id] {
            const std::string name = "Monitor " + std::to_string(id);
            for (std::size_t pass = 0; pass < jobs.size(); ++pass) {
                {
                    std::unique_lock<std::mutex> access(lock);
                    changed.wait(access, [&] { return !writing && waitingWriters == 0; });
                    ++reading;
                }
                log(name + " starts reading");
                int ready = std::count(table.begin(), table.end(), State::Ready);
                usleep(2000);  // Simulate work so the concurrent reads are visible in the log.
                log(name + " finishes reading (ready=" + std::to_string(ready) + ")");
                {
                    std::lock_guard<std::mutex> access(lock);
                    --reading;
                }
                changed.notify_all();
                usleep(2000);
            }
        });
    }
    tasks.push_back([&] {
        for (std::size_t i = 0; i < jobs.size(); ++i) {
            {
                std::unique_lock<std::mutex> access(lock);
                ++waitingWriters;
                log("Kernel waiting to write P" + std::to_string(jobs[i].pid));
                changed.wait(access, [&] { return !writing && reading == 0; });
                --waitingWriters;
                writing = true;
            }
            table[i] = State::Ready;
            log("Kernel sets P" + std::to_string(jobs[i].pid) + " READY");
            {
                std::lock_guard<std::mutex> access(lock);
                writing = false;
            }
            changed.notify_all();
            usleep(2000);
        }
    });
    ThreadGroup().run(tasks);
    std::cout << "Process table: " << std::count(table.begin(), table.end(), State::Ready)
              << '/' << jobs.size() << " jobs READY. All threads joined.\n";
}

long long countInParallel(const ThreadSettings& settings, bool protectedUpdate) {
    std::atomic<long long> counter{0};
    std::mutex lock;
    std::vector<std::function<void()>> tasks;
    for (int id = 0; id < settings.counters; ++id) {
        tasks.push_back([&] {
            for (int i = 0; i < settings.increments; ++i) {
                if (protectedUpdate) {
                    std::lock_guard<std::mutex> access(lock);
                    counter.store(counter.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
                } else {
                    // Separate load and store make a lost update possible without C++ undefined behavior.
                    long long current = counter.load(std::memory_order_relaxed);
                    if (i % 128 == 0) sched_yield();
                    counter.store(current + 1, std::memory_order_relaxed);
                }
            }
        });
    }
    ThreadGroup().run(tasks);
    return counter.load(std::memory_order_relaxed);
}

std::vector<Metric> runThreads(const std::vector<Job>& jobs, const std::string& path) {
    ThreadSettings settings = readThreadSettings(path);
    runSpooler(jobs, settings);
    runProcessTable(jobs, settings);
    long long expected = 1LL * settings.counters * settings.increments;
    long long unprotected = countInParallel(settings, false);
    long long protectedCount = countInParallel(settings, true);
    std::cout << "\nCounter race | " << settings.counters << " threads x " << settings.increments << '\n' << std::left
              << std::setw(25) << "Update" << std::setw(13) << "Expected" << "Actual\n"
              << std::setw(25) << "Without mutex" << std::setw(13) << expected << unprotected << '\n'
              << std::setw(25) << "With mutex" << std::setw(13) << expected << protectedCount << '\n';
    if (protectedCount != expected) throw std::runtime_error("Protected counter failed.");
    return {{"Expected", static_cast<double>(expected)},
            {"Without mutex", static_cast<double>(unprotected)},
            {"With mutex", static_cast<double>(protectedCount)}};
}

#ifdef USE_RAYLIB
namespace gui {
const Color ink = {26, 39, 51, 255};
const Color paper = {245, 247, 248, 255};
const Color teal = {0, 108, 105, 255};
const Color muted = {69, 91, 104, 255};
const Color guide = {220, 229, 233, 255};
const Color tint = {230, 243, 241, 255};
const Color warning = {157, 68, 24, 255};

enum Page { Home, Cpu, Threads, Deadlock, Memory, DiskPage, Automation };
const char* titles[] = {"Overview", "CPU scheduling", "Threads", "Deadlock", "Memory", "Disk scheduling", "Automation"};
const char* descriptions[] = {
    "",
    "Six schedulers, Gantt charts and real child processes.",
    "Bounded buffer, process table and shared counter.",
    "Banker's requests, deadlock detection and victim selection.",
    "Best Fit, Worst Fit and Next Fit on dynamic partitions.",
    "Compare head movement across four policies.",
    "Build, run every lab module and record the Linux checks."
};

struct Output {
    std::string text;
    std::vector<Metric> metrics;
    bool complete = false;
    bool failed = false;
};

bool hit(Rectangle area) {
    return IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), area);
}

bool button(Rectangle area, const char* label, bool primary = false) {
    bool hover = CheckCollisionPointRec(GetMousePosition(), area);
    DrawRectangleRounded(area, 0.19f, 6, primary ? teal : (hover ? guide : WHITE));
    DrawText(label, static_cast<int>(area.x) + 13, static_cast<int>(area.y + (area.height - 17) / 2),
             17, primary ? WHITE : ink);
    return hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

void runAutomation(const std::string& jobsPath) {
    // The temporary directory is native Linux storage, including when the app lives on /mnt/e.
    char folder[] = "/tmp/niit-os-logs.XXXXXX";
    if (!mkdtemp(folder)) throw std::system_error(errno, std::generic_category(), "mkdtemp");
    std::cout << "Log directory: " << folder << "\n\n";
    const char* path = jobsPath.c_str();
    pid_t child = fork();
    if (child < 0) throw std::system_error(errno, std::generic_category(), "fork");
    if (child == 0) {
        execl("/bin/bash", "bash", "run_all.sh", path, folder, static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    pid_t result;
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    if (result < 0) throw std::system_error(errno, std::generic_category(), "waitpid");

    std::ifstream errors(std::string(folder) + "/errors.log");
    if (errors.peek() != EOF) {
        std::cout << "Errors and warnings\n" << errors.rdbuf() << '\n';
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        throw std::runtime_error("run_all.sh failed. See the log directory above.");
    }
    std::ifstream summary(std::string(folder) + "/summary.txt");
    std::ifstream automation(std::string(folder) + "/automation.log");
    if (!summary || !automation) throw std::runtime_error("Could not read the automation logs.");
    std::cout << "Average waiting times (ascending)\n" << summary.rdbuf()
              << "\nProcess lifecycle and permissions\n" << automation.rdbuf();
}

Output runPage(Page page, const std::vector<Job>& jobs, const std::string& path,
               const std::string& folder, int quantum) {
    std::ostringstream log;
    Output output;
    // Only one module runs at a time. The GUI thread does not write to std::cout.
    struct RestoreOutput {
        std::streambuf* buffer;
        ~RestoreOutput() { std::cout.rdbuf(buffer); }
    } restore{std::cout.rdbuf(log.rdbuf())};
    try {
        switch (page) {
            case Cpu: output.metrics = runCpu(jobs, quantum); break;
            case Threads: output.metrics = runThreads(jobs, folder + "threads.txt"); break;
            case Deadlock: runBanker(folder + "banker.txt"); runDetection(folder + "detection.txt"); break;
            case Memory: output.metrics = runMemory(jobs, folder + "memory.txt"); break;
            case Automation: runAutomation(path); break;
            default: break;
        }
    } catch (const std::exception& error) {
        log << "\nError: " << error.what() << '\n';
        output.failed = true;
    }
    output.text = log.str();
    output.complete = true;
    return output;
}

void drawMetrics(Page page, const std::vector<Metric>& values) {
    const int x = 248, y = 158;
    const char* label = page == Cpu ? "Average waiting time"
                       : page == Threads ? "Counter increments" : "Largest free hole (KB)";
    DrawRectangleRounded({x, y, 844, 159}, 0.08f, 6, WHITE);
    DrawText(label, x + 18, y + 13, 18, ink);
    double maxValue = 1;
    double minValue = values.front().value;
    for (const Metric& value : values) {
        maxValue = std::max(maxValue, value.value);
        minValue = std::min(minValue, value.value);
    }

    for (std::size_t i = 0; i < values.size(); ++i) {
        int column = static_cast<int>(i) / 3;
        int row = static_cast<int>(i) % 3;
        int left = x + 18 + column * 410;
        int yy = y + 48 + row * 34;
        const Metric& item = values[i];
        int trackWidth = values.size() > 3 ? 189 : 570;
        int width = static_cast<int>(trackWidth * item.value / maxValue);
        bool highlighted = page != Cpu || item.value == minValue;
        DrawText(item.label.c_str(), left, yy, 16, ink);
        DrawRectangle(left + 130, yy + 3, trackWidth, 11, tint);
        DrawRectangle(left + 130, yy + 3, width, 11, highlighted ? teal : muted);
        DrawText(TextFormat(page == Cpu ? "%.2f" : "%.0f", item.value), left + 141 + trackWidth,
                 yy, 15, muted);
    }
}

void drawOutput(const std::vector<std::string>& lines, int top, int& scroll) {
    const Rectangle area = {248, static_cast<float>(top), 844, static_cast<float>(678 - top)};
    DrawRectangleRounded(area, 0.08f, 6, WHITE);
    DrawText("Results", 266, top + 13, 18, ink);
    const int visible = static_cast<int>(area.height - 50) / 18;
    int maxScroll = std::max(0, static_cast<int>(lines.size()) - visible);
    if (CheckCollisionPointRec(GetMousePosition(), area)) {
        scroll -= static_cast<int>(GetMouseWheelMove()) * 3;
    }
    if (IsKeyPressed(KEY_PAGE_UP)) scroll -= visible;
    if (IsKeyPressed(KEY_PAGE_DOWN)) scroll += visible;
    if (IsKeyPressed(KEY_HOME)) scroll = 0;
    if (IsKeyPressed(KEY_END)) scroll = maxScroll;
    scroll = std::clamp(scroll, 0, maxScroll);

    for (int i = 0; i < visible && scroll + i < static_cast<int>(lines.size()); ++i) {
        const std::string& line = lines[scroll + i];
        Color color = muted;
        if (line.find("DENIED") != std::string::npos || line.find("Error:") != std::string::npos ||
            line.find("fragmentation") != std::string::npos) color = warning;
        if (line.find("GRANTED") != std::string::npos || line.find("Recommendation") != std::string::npos) {
            color = teal;
        }
        // Fixed-width cells keep the existing result tables aligned.
        for (std::size_t j = 0; j < line.size(); ++j) {
            if (line[j] != ' ') {
                DrawTextCodepoint(GetFontDefault(), static_cast<unsigned char>(line[j]),
                                  {266.0f + 8.4f * j, top + 39.0f + 18.0f * i}, 14, color);
            }
        }
    }
    if (maxScroll > 0) {
        DrawText(TextFormat("%d-%d / %d", scroll + 1, std::min(scroll + visible, static_cast<int>(lines.size())),
                            static_cast<int>(lines.size())), 973, top + 15, 14, muted);
        int rail = visible * 18;
        int thumb = std::max(12, rail * visible / static_cast<int>(lines.size()));
        DrawRectangle(1077, top + 39, 4, rail, guide);
        DrawRectangle(1077, top + 39 + scroll * (rail - thumb) / maxScroll, 4, thumb, teal);
    }
}

std::vector<std::string> wrapOutput(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        // The results panel fits 95 monospace cells on each row.
        for (std::size_t i = 0; i < line.size(); i += 95) lines.push_back(line.substr(i, 95));
        if (line.empty() && !lines.empty()) lines.emplace_back();
    }
    return lines;
}

void drawDisk(const Disk& disk, const std::vector<Result>& results, int& selected) {
    DrawText(TextFormat("Head %d  /  %s  /  tracks 0-%d", disk.head, disk.direction.c_str(), disk.lastTrack),
             249, 112, 15, muted);
    const int keys[] = {KEY_ONE, KEY_TWO, KEY_THREE, KEY_FOUR};
    for (int i = 0; i < 4; ++i) {
        Rectangle tab = {248.0f + i * 213.0f, 142, 205, 46};
        std::string label = results[i].name + "   /   " + std::to_string(results[i].total);
        if (button(tab, label.c_str(), i == selected) || IsKeyPressed(keys[i])) selected = i;
    }

    DrawRectangleRounded({248, 201, 844, 294}, 0.07f, 6, WHITE);
    const int left = 291, right = 1022, top = 259, bottom = 447;
    const Result& result = results[selected];
    auto xForTrack = [&](int track) { return left + static_cast<float>(track) / disk.lastTrack * (right - left); };
    DrawText("Track position", 266, 215, 18, ink);
    int tickCount = std::min(4, disk.lastTrack);
    for (int i = 0; i <= tickCount; ++i) {
        int track = static_cast<int>(1LL * disk.lastTrack * i / tickCount);
        int x = static_cast<int>(xForTrack(track));
        DrawLine(x, top, x, bottom, guide);
        DrawText(TextFormat("%d", track), x - 5, 240, 14, muted);
    }

    Vector2 previous = {xForTrack(disk.head), static_cast<float>(top)};
    DrawCircleV(previous, 5, teal);
    DrawText("Start", static_cast<int>(previous.x) + 7, top - 4, 14, ink);
    for (std::size_t i = 0; i < result.stops.size(); ++i) {
        const Stop& stop = result.stops[i];
        float y = top + (bottom - top) * static_cast<float>(i + 1) / result.stops.size();
        Vector2 point = {xForTrack(stop.track), y};
        DrawLineEx(previous, point, 2, teal);
        DrawCircleV(point, 4, stop.label.front() == 'P' ? teal : ORANGE);
        if (result.stops.size() <= 16) {
            int x = static_cast<int>(point.x);
            int width = MeasureText(stop.label.c_str(), 14);
            x = x + width + 10 < 1078 ? x + 7 : x - width - 7;
            DrawText(stop.label.c_str(), x, static_cast<int>(y) - 6, 14, ink);
        }
        previous = point;
    }
    const Result& best = bestResult(results);
    DrawText(TextFormat("Lowest movement: %s (%lld tracks)", best.name.c_str(), best.total),
             266, 467, 16, teal);
}

void editQuantum(std::string& quantum, bool& focused) {
    Rectangle field = {803, 109, 112, 37};
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) focused = hit(field);
    if (focused) {
        int code = GetCharPressed();
        while (code > 0) {
            if (code >= '0' && code <= '9' && quantum.size() < 6) quantum += static_cast<char>(code);
            code = GetCharPressed();
        }
        if (IsKeyPressed(KEY_BACKSPACE) && !quantum.empty()) quantum.pop_back();
        if (IsKeyPressed(KEY_ENTER)) focused = false;
    }
    DrawText("RR quantum", 696, 120, 16, muted);
    DrawRectangleRounded(field, 0.19f, 6, focused ? tint : WHITE);
    DrawText(quantum.c_str(), 816, 119, 17, ink);
}

void showLab(const Disk& disk, const std::vector<Result>& diskResults, const std::vector<Job>& jobs,
             const std::string& path, const std::string& folder) {
    SetConfigFlags(FLAG_WINDOW_HIGHDPI);
    InitWindow(1120, 700, "NIIT-OS Simulator");
    SetTargetFPS(60);

    Page active = Home, runningPage = Home;
    std::array<Output, 7> output;
    std::array<std::vector<std::string>, 7> lines;
    std::future<Output> pending;
    std::string quantum = "3";
    bool quantumFocused = false;
    int scroll = 0, selectedDisk = 0, lastDisk = -1;

    auto select = [&](Page page) {
        if (active != page) {
            active = page;
            scroll = 0;
            quantumFocused = false;
        }
    };
    auto start = [&] {
        if (pending.valid()) return;
        int q = quantum.empty() ? 0 : std::stoi(quantum);
        if (active == Cpu && q < 1) {
            output[Cpu] = {"Enter a positive Round Robin quantum.", {}, true, true};
            lines[Cpu] = wrapOutput(output[Cpu].text);
            return;
        }
        runningPage = active;
        pending = std::async(std::launch::async, [&, page = active, q] {
            return runPage(page, jobs, path, folder, q);
        });
        scroll = 0;
    };

    while (!WindowShouldClose()) {
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            output[runningPage] = pending.get();
            lines[runningPage] = wrapOutput(output[runningPage].text);
        }
        BeginDrawing();
        ClearBackground(paper);
        DrawRectangle(0, 0, 222, 700, guide);
        DrawRectangle(0, 0, 222, 97, teal);
        DrawText("NIIT-OS", 23, 21, 29, WHITE);
        DrawText("Operating Systems Lab", 24, 58, 15, WHITE);
        DrawText("F1-F6   Open module", 22, 618, 14, muted);
        DrawText("Esc       Close", 22, 643, 14, muted);

        const int shortcuts[] = {0, KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6};
        for (int i = Home; i <= Automation; ++i) {
            if (button({14, 120.0f + i * 53.0f, 194, 42}, titles[i], i == active) ||
                (i != Home && IsKeyPressed(shortcuts[i]))) {
                select(static_cast<Page>(i));
            }
        }

        DrawText(active == Home ? "Operating systems lab" : titles[active], 248, 35, 37, ink);
        if (active == Home) {
            DrawText(TextFormat("%zu jobs loaded. Choose a module to run.", jobs.size()), 249, 85, 18, muted);
            for (int i = Cpu; i <= Automation; ++i) {
                int x = 248 + ((i - 1) % 2) * 429;
                int y = 134 + ((i - 1) / 2) * 149;
                Rectangle card = {static_cast<float>(x), static_cast<float>(y), 414, 129};
                bool hover = CheckCollisionPointRec(GetMousePosition(), card);
                DrawRectangleRounded(card, 0.08f, 8, hover ? tint : WHITE);
                DrawText(titles[i], x + 19, y + 25, 23, teal);
                DrawText(descriptions[i], x + 19, y + 68, 14, muted);
                if (hit(card)) select(static_cast<Page>(i));
            }
        } else {
            DrawText(descriptions[active], 249, 85, 18, muted);
            if (active == DiskPage) {
                drawDisk(disk, diskResults, selectedDisk);
                if (selectedDisk != lastDisk) {
                    std::ostringstream table;
                    writeDiskTable(table, diskResults[selectedDisk]);
                    lines[DiskPage] = wrapOutput(table.str());
                    lastDisk = selectedDisk;
                    scroll = 0;
                }
                drawOutput(lines[DiskPage], 505, scroll);
            } else {
                if (active == Cpu) editQuantum(quantum, quantumFocused);
                bool clicked = button({932, 109, 160, 37}, active == Automation ? "Run all checks" : "Run module",
                                      !pending.valid());
                bool firstRun = !output[active].complete && active != Automation;
                if (clicked || IsKeyPressed(KEY_ENTER) || (firstRun && !pending.valid())) start();
                if (pending.valid() && runningPage == active) {
                    DrawText("Running...", 249, 119, 16, teal);
                } else if (output[active].complete) {
                    DrawText(output[active].failed ? "Run failed" : "Run complete", 249, 119, 16,
                             output[active].failed ? warning : teal);
                } else if (active == Automation) {
                    DrawText("Runs with the sample quantum of 3.", 249, 119, 16, muted);
                }
                if (!output[active].metrics.empty()) drawMetrics(active, output[active].metrics);
                int top = output[active].metrics.empty() ? 159 : 328;
                drawOutput(lines[active], top, scroll);
            }
        }
        EndDrawing();
    }
    CloseWindow();
    if (pending.valid()) pending.wait();
}
}  // namespace gui
#endif

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string(argv[1]) == "--hold") {
        std::cout << "Simulator ready (PID " << getpid() << ")\n" << std::flush;
        while (true) pause();  // Used by run_all.sh for the ps and kill demonstration.
    }
    if (argc > 2) {
        std::cerr << "Usage: " << argv[0] << " [jobs.txt]\n";
        return 1;
    }

    const std::string path = argc == 2 ? argv[1] : "jobs.txt";
    std::size_t slash = path.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    Disk disk;
    std::vector<Job> jobs;
    if (!readJobs(path, disk, jobs)) return 1;

    const std::vector<Result> results = scheduleDisk(disk, jobs);
#ifdef USE_RAYLIB
    gui::showLab(disk, results, jobs, path, folder);
    return 0;
#else
    std::string choice;
    while (true) {
        std::cout << "\nNIIT-OS Simulator\n1. Disk scheduling\n";
        std::cout << "3. CPU scheduling and child processes\n4. Threads and synchronization\n"
                  << "5. Deadlock avoidance, detection and recovery\n6. Memory allocation\n"
                  << "0. Exit\nChoice: ";
        if (!std::getline(std::cin, choice) || choice == "0") return 0;
        try {
            if (choice == "1") {
                printResults(disk, results);
            } else if (choice == "3") {
                std::cout << "Round Robin quantum: ";
                std::string line, extra;
                if (!std::getline(std::cin, line)) throw std::runtime_error("Expected a Round Robin quantum.");
                std::istringstream input(line);
                int quantum;
                if (!(input >> quantum) || quantum <= 0 || input >> extra) {
                    throw std::runtime_error("Round Robin quantum must be a positive integer.");
                }
                runCpu(jobs, quantum);
            } else if (choice == "4") {
                runThreads(jobs, folder + "threads.txt");
            } else if (choice == "5") {
                runBanker(folder + "banker.txt");
                runDetection(folder + "detection.txt");
            } else if (choice == "6") {
                runMemory(jobs, folder + "memory.txt");
            } else {
                std::cout << "Choose an option from the menu.\n";
            }
        } catch (const std::exception& error) {
            std::cerr << "Error: " << error.what() << '\n';
            return 1;
        }
    }
#endif
}
