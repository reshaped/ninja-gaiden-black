#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <thread>
#include "fiber.h"
#include "file/partition.h"
#include "game/frame.h"
#include "system/task.h"
#include "input/gamepad.h"

#ifdef NDEBUG
#error The source task test needs assertions in every configuration
#endif

int frame_steps;
// No time passes for the processor here.
extern "C" __int64 ngb_game_cycles()
{
    return 0;
}
PartitionTable partitions;
int partitions_load_status;
extern int tasks_step_count;
extern char partition_info_buffer[];

namespace
{
constexpr int archive = 1;
constexpr char path[] = "test.afs";

struct Observation {
    int step;
    int slot;
    const char *event;
};

struct Run {
    int first_step;
    int input;
    int requests;
    int returns;
    int destroyed;
    int replacements;
    int polls;
    int updates;
    int sends;
    Observation log[5];
    int count;
};

Run run;

void record(const char *event)
{
    assert(run.count < 5);
    run.log[run.count++] = {tasks_step_count - run.first_step + 1, task_current,
                            event};
}

void expect(int index, int step, int slot, const char *event)
{
    assert(index < run.count);
    const auto &o = run.log[index];
    assert(o.step == step && o.slot == slot && !std::strcmp(o.event, event));
}

void sibling()
{
    record("entry");
}

struct Local {
    volatile int value;
    ~Local()
    {
        ++run.destroyed;
    }
};

void caller()
{
    record("entry");
    task_start(0, sibling);
    task_start(2, sibling);
    Local local{run.input};
    assert(ngb::on_stack(tasks[1].fiber, &local));
    partition_open_wait(archive, path);
    assert(task_current == 1 && partitions_load_status == PARTITIONS_LOAD_IDLE);
    assert(local.value == -run.input && ngb::on_stack(tasks[1].fiber, &local));
    ++run.returns;
    record("return");
    task_leave(2);
    assert(local.value == -run.input);
    record("exit");
}

TaskListEntry held[] = {{1, caller}, {0, nullptr}};

void begin(int input)
{
    run = {};
    run.first_step = tasks_step_count;
    run.input = input;
    partitions = {};
    partitions_load_status = PARTITIONS_LOAD_IDLE;
    frame_steps = 1;
    task_start(1, caller);
    assert(!ngb::on_stack(tasks[1].fiber, &input));
    tasks_run();
    assert(run.count == 2 && run.requests == 1 && run.returns == 0);
    expect(0, 1, 1, "entry");
    expect(1, 1, 2, "entry");
    assert(tasks[1].wait == 1 && ngb::visits(tasks[1].fiber) == 1);
    assert(ngb::live_stacks() == 2);
    run.input = -input;
    tasks_run();
    expect(2, 2, 0, "entry");
    assert(run.count == 3 && run.returns == 0 && run.destroyed == 0);
    assert(tasks[1].wait == 1 && ngb::visits(tasks[1].fiber) == 2);
    assert(ngb::live_stacks() == 1);
}

void check_empty()
{
    assert(task_current == TASK_NONE && ngb::live_stacks() == 0);
    for (const auto &task : tasks) {
        assert(task.flags == 0 && !task.fiber);
    }
    assert(run.requests == 1 && run.destroyed == 1);
}

void resume(int input)
{
    begin(input);
    tasks_hold(held);
    partitions_load_status = PARTITIONS_LOAD_IDLE;
    tasks_run();
    assert(task_state(1) == (TASK_ALIVE | TASK_STATE_HELD));
    assert(ngb::visits(tasks[1].fiber) == 2 && tasks[1].wait == 1);
    assert(run.returns == 0);
    tasks_release(held);
    tasks_run();
    expect(3, 4, 1, "return");
    assert(run.returns == 1 && run.destroyed == 0);
    assert(tasks[1].wait == 2 && ngb::visits(tasks[1].fiber) == 3);

    tasks_hold(held);
    tasks_run();
    assert(tasks[1].wait == 2 && ngb::visits(tasks[1].fiber) == 3);
    tasks_release(held);
    frame_steps = 2;
    tasks_run();
    expect(4, 7, 1, "exit");
    assert(tasks_steps_made == 2 && run.returns == 1);
    assert(run.polls == 1 && run.updates == 1 && run.sends == 1);
    check_empty();
}

void replacement()
{
    ++run.replacements;
    record("replacement");
}

void cancel(int input)
{
    begin(input);
    task_end(1);
    check_empty();
    task_start(1, replacement);
    partitions_load_status = PARTITIONS_LOAD_IDLE;
    tasks_run();
    tasks_run();
    expect(3, 3, 1, "replacement");
    assert(run.count == 4 && run.replacements == 1 && run.returns == 0);
    check_empty();
}

void exercise()
{
    tasks_init();
    for (int i = 1; i <= 100; ++i) {
        resume(i);
    }
    for (int i = 0; i < run.count; ++i) {
        const auto &o = run.log[i];
        std::printf("step %d slot %d %s\n", o.step, o.slot, o.event);
    }
    std::printf("100 resumes, per run requests=%d returns=%d extra polls=%d\n",
                run.requests, run.returns, run.polls);
    for (int i = 1; i <= 100; ++i) {
        cancel(i);
    }
    std::printf("100 cancellations, per run old returns=%d replacements=%d "
                "live stacks=%d\n",
                run.returns, run.replacements, ngb::live_stacks());
}

// a failure after suspension must end this test process on the task stack, at
// the throw, before a destructor or another slot can run
void exercise_failure()
{
    struct Failure {};
    tasks_init();
    std::set_terminate([] {
        int marker = 0;
        assert(task_current == 1 && ngb::on_stack(tasks[1].fiber, &marker));
        assert(ngb::visits(tasks[1].fiber) == 2);
        assert(run.destroyed == 0);
        try {
            assert(std::current_exception());
            std::rethrow_exception(std::current_exception());
        } catch (const Failure &) {
            std::_Exit(EXIT_SUCCESS);
        } catch (...) {
            std::_Exit(EXIT_FAILURE);
        }
    });
    task_start(1, [] {
        Local local{0};
        task_leave(1);
        throw Failure{};
    });
    tasks_run();
    tasks_run();
    std::_Exit(EXIT_FAILURE);
}
} // namespace

void partition_set_path(int partition, const char *name)
{
    assert(task_current == 1 && partition == archive &&
           !std::strcmp(name, path));
    assert(partitions.partitions[archive] ==
           reinterpret_cast<ADXF_PTINFO *>(partition_info_buffer));
    assert(run.requests == 0);
    ++run.requests;
    partitions_load_status = PARTITIONS_LOAD_RUNNING;
}

void gamepads_poll()
{
    assert(tasks_steps_made == 1 && tasks[1].wait == 1 && run.polls == 0);
    ++run.polls;
}

void pads_update()
{
    assert(run.polls == 1 && run.updates == 0);
    ++run.updates;
}

void gamepads_send_rumble()
{
    assert(run.updates == 1 && run.sends == 0);
    ++run.sends;
}

int main(int argc, char **argv)
{
    assert(argc == 1 || (argc == 2 && !std::strcmp(argv[1], "--fail-task")));
    std::thread simulation(argc == 1 ? exercise : exercise_failure);
    simulation.join();
}
