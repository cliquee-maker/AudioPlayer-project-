#include "api/RateLimiter.hpp"

#include <algorithm>

RateLimiter::RateLimiter(int intervalMs, QObject* parent)
    : QObject(parent), intervalMs_(std::max(0, intervalMs)) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &RateLimiter::dispatchNext);
    clock_.start();
    lastStartMs_ = -intervalMs_;
}

void RateLimiter::setIntervalMs(int ms) {
    intervalMs_ = std::max(0, ms);
}

int RateLimiter::intervalMs() const {
    return intervalMs_;
}

void RateLimiter::submit(std::function<void()> task) {
    if (!task) return;
    queue_.append(std::move(task));
    scheduleNext();
}

int RateLimiter::pending() const {
    return static_cast<int>(queue_.size());
}

void RateLimiter::clear() {
    queue_.clear();
    timer_.stop();
}

void RateLimiter::scheduleNext() {
    if (timer_.isActive() || queue_.isEmpty()) return;

    const qint64 sinceLastStart = clock_.elapsed() - lastStartMs_;
    const qint64 waitMs = static_cast<qint64>(intervalMs_) - sinceLastStart;
    timer_.start(static_cast<int>(std::max<qint64>(0, waitMs)));
}

void RateLimiter::dispatchNext() {
    if (queue_.isEmpty()) return;

    std::function<void()> task = queue_.takeFirst();
    lastStartMs_ = clock_.elapsed();
    task();
    scheduleNext();
}
