struct TaskState {
    uint32 back_link,
    vaddr esp0,
    uint32 ss0,
}

struct Process {
    vaddr esp,
    uint32 eip,
    TaskState task,
}

int32 main() {
    Process process;
    process.esp = 100;
    process.eip = 200;
    process.task.back_link = 12;
    process.task.esp0 = 300;
    process.task.ss0 = 400;
    return process.task.back_link + process.eip;
}
