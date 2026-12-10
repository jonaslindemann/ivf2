// Timers, tweens and behaviors whose callbacks change what is being updated.

#include "test_main.h"

#include <ivf/behaviors.h>
#include <ivf/cube.h>
#include <ivf/render_context.h>
#include <ivf/timer_manager.h>

#include <memory>

using namespace ivf;

IVF_TEST(timers_can_be_added_in_a_callback)
{
    auto *timers = TimerManager::instance();
    int fired = 0;
    timers->after(1.0f, [&] {
        for (int i = 0; i < 100; ++i) // enough to move the list in memory
            timers->after(1.0f, [&fired] { ++fired; });
    });
    timers->update(1.0f);
    IVF_CHECK(fired == 0);
    timers->update(1.0f);
    IVF_CHECK(fired == 100);
    timers->update(5.0f);
    IVF_CHECK(fired == 100);
}

IVF_TEST(cancelled_timers_are_freed)
{
    auto *timers = TimerManager::instance();
    auto owned = std::make_shared<int>(0);
    const std::weak_ptr<int> weak = owned;
    int id = 0;
    id = timers->every(0.5f, [&id, timers, owned = std::move(owned)] {
        if (++*owned == 3)
            timers->cancel(id);
    });
    for (int i = 0; i < 2; ++i)
        timers->update(0.5f);
    IVF_CHECK(!weak.expired() && *weak.lock() == 2);
    timers->update(0.5f);
    IVF_CHECK(weak.expired());
}

IVF_TEST(timers_can_be_cleared_in_a_callback)
{
    auto *timers = TimerManager::instance();
    int fired = 0;
    timers->every(1.0f, [&] {
        ++fired;
        timers->after(1.0f, [&fired] { fired += 100; });
        timers->clear();
        timers->after(1.0f, [&fired] { fired += 10; });
    });
    timers->after(1.0f, [&fired] { fired += 1000; });
    timers->update(1.0f);
    IVF_CHECK(fired == 1);
    timers->update(1.0f);
    IVF_CHECK(fired == 11);
}

IVF_TEST(behaviors_can_change_the_behaviors)
{
    auto context = RenderContext::create(nullptr);
    context->makeCurrent();
    auto cube = Cube::create();
    int first = 0, second = 0, third = 0;
    auto removed = LambdaBehavior::create([&second](Node *, float) { ++second; });
    cube->addBehavior(LambdaBehavior::create([&](Node *node, float) {
        if (++first > 1)
            return;
        node->removeBehavior(removed);
        for (int i = 0; i < 20; ++i)
            node->addBehavior(LambdaBehavior::create([&third](Node *, float) { ++third; }));
    }));
    cube->addBehavior(removed);
    cube->updateBehaviors(cube.get(), 0.1f);
    IVF_CHECK(first == 1 && second == 0 && third == 0);
    cube->updateBehaviors(cube.get(), 0.1f);
    IVF_CHECK(first == 2 && second == 0 && third == 20);
    IVF_CHECK(cube->behaviors().size() == 21);
    RenderContext::clearCurrent();
}

IVF_TEST_MAIN()
