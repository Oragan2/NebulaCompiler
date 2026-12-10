enum State {
    READY,
    RUNNING,
    FINISHED,
    ZOMBIE
}

struct Process {
    vaddr esp,
    uint32 eip,
    vaddr kstack,
    uint32 pid,
    uint32 state
}

struct CPUCore {
    uint16 coreNumber,
    Process currentProcess
}

uint32 LPID = 0;
CPUCore core1;

void newProcess(vaddr func) {
    Process process;
    process.pid = LPID;
    LPID = LPID + 1;
    process.state = State::READY;
    process.kstack = func;
}

int32 main() {
    newProcess(0);
    return 0;
}
