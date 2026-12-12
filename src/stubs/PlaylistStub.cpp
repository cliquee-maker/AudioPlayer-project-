#include "library/Playlist.hpp"

#include "library/Track.hpp"

#include <QRandomGenerator>

#include <utility>

// Временная заглушка вместо src/library/Playlist.cpp — данные живут в памяти,
// save()/load() вернут false, пока не будет формат .plst на nlohmann.

Playlist::Playlist(QObject* parent) : QObject(parent) {}

void Playlist::add(const Track& track) {
    tracks_.push_back(track);
    if (shuffle_) originalTracks_.push_back(track);
    emit changed();
}

void Playlist::insert(int index, const Track& track) {
    if (index < 0) index = 0;
    if (index > static_cast<int>(tracks_.size())) index = static_cast<int>(tracks_.size());
    tracks_.insert(tracks_.begin() + index, track);
    if (shuffle_) originalTracks_.insert(originalTracks_.begin() + index, track);
    if (index <= currentIndex_) ++currentIndex_;
    emit changed();
}

void Playlist::removeAt(int index) {
    if (index < 0 || index >= static_cast<int>(tracks_.size())) return;
    const int before = currentIndex_;
    const bool removedCurrent = index == before;
    if (shuffle_) {
        // Тот же файл мог звучать в очереди не раз — удаляем одно вхождение.
        const std::filesystem::path removedPath = tracks_[index].path;
        for (auto it = originalTracks_.begin(); it != originalTracks_.end(); ++it) {
            if (it->path == removedPath) {
                originalTracks_.erase(it);
                break;
            }
        }
    }
    tracks_.erase(tracks_.begin() + index);
    if (index < currentIndex_) {
        --currentIndex_;
    } else if (index == currentIndex_) {
        if (currentIndex_ >= static_cast<int>(tracks_.size())) {
            currentIndex_ = tracks_.empty() ? -1 : static_cast<int>(tracks_.size()) - 1;
        }
    }
    emit changed();
    // Удаление текущего трека меняет сам воспроизводимый объект, даже когда
    // числовой индекс остаётся прежним (середина списка).
    if (removedCurrent || currentIndex_ != before) emit currentChanged(currentIndex_);
}

void Playlist::move(int from, int to) {
    const int size = static_cast<int>(tracks_.size());
    if (from < 0 || from >= size || to < 0 || to >= size || from == to) return;
    Track track = tracks_[from];
    tracks_.erase(tracks_.begin() + from);
    tracks_.insert(tracks_.begin() + to, track);

    const int before = currentIndex_;
    if (currentIndex_ == from) {
        currentIndex_ = to;
    } else if (from < currentIndex_ && to >= currentIndex_) {
        --currentIndex_;
    } else if (from > currentIndex_ && to <= currentIndex_) {
        ++currentIndex_;
    }
    emit changed();
    if (currentIndex_ != before) emit currentChanged(currentIndex_);
}

void Playlist::clear() {
    const int before = currentIndex_;
    tracks_.clear();
    originalTracks_.clear();
    currentIndex_ = -1;
    emit changed();
    if (before != -1) emit currentChanged(-1);
}

int Playlist::size() const {
    return static_cast<int>(tracks_.size());
}

const Track& Playlist::at(int index) const {
    return tracks_.at(static_cast<std::size_t>(index));
}

int Playlist::currentIndex() const {
    return currentIndex_;
}

void Playlist::setCurrentIndex(int index) {
    if (index == currentIndex_) return;
    if (index < -1 || index >= static_cast<int>(tracks_.size())) return;
    currentIndex_ = index;
    emit currentChanged(currentIndex_);
}

const Track* Playlist::current() const {
    if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(tracks_.size())) return nullptr;
    return &tracks_[static_cast<std::size_t>(currentIndex_)];
}

Playlist::Repeat Playlist::repeat() const {
    return repeat_;
}

void Playlist::setRepeat(Repeat mode) {
    if (repeat_ == mode) return;
    repeat_ = mode;
    emit repeatChanged(repeat_);
}

bool Playlist::shuffle() const {
    return shuffle_;
}

void Playlist::replaceTracks(const std::vector<Track>& tracks) {
    const int before = currentIndex_;
    tracks_ = tracks;
    if (shuffle_) {
        originalTracks_ = tracks;
    } else {
        originalTracks_.clear();
    }
    currentIndex_ = tracks_.empty() ? -1 : 0;
    if (shuffle_) shuffleFrom(1);  // первый выбранный трек остаётся на месте
    emit changed();
    // Непустой список всегда меняет воспроизводимый объект, даже при прежнем
    // индексе 0: сигнал открывает первый трек новой очереди.
    if (currentIndex_ >= 0 || before >= 0) emit currentChanged(currentIndex_);
}

void Playlist::shuffleFrom(int start) {
    if (start < 0) start = 0;
    const int size = static_cast<int>(tracks_.size());
    if (size - start < 2) return;
    for (int i = start; i < size; ++i) {
        const int j = start + QRandomGenerator::global()->bounded(size - start);
        if (i != j) std::swap(tracks_[static_cast<std::size_t>(i)],
                              tracks_[static_cast<std::size_t>(j)]);
    }
}

void Playlist::setShuffle(bool on) {
    if (shuffle_ == on) return;
    if (on) {
        originalTracks_ = tracks_;
        shuffle_ = true;
        shuffleFrom(currentIndex_ < 0 ? 0 : currentIndex_ + 1);
        emit changed();
        return;
    }

    const int before = currentIndex_;
    const bool hadCurrent = before >= 0 && before < static_cast<int>(tracks_.size());
    const std::filesystem::path currentPath =
        hadCurrent ? tracks_[static_cast<std::size_t>(before)].path : std::filesystem::path();
    tracks_ = originalTracks_;
    originalTracks_.clear();
    shuffle_ = false;

    int index = -1;
    if (hadCurrent) {
        for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
            if (tracks_[static_cast<std::size_t>(i)].path == currentPath) {
                index = i;
                break;
            }
        }
    }
    currentIndex_ = index;
    emit changed();
    if (before != currentIndex_) emit currentChanged(currentIndex_);
}

bool Playlist::save(const std::filesystem::path&) const {
    return false;
}

bool Playlist::load(const std::filesystem::path&) {
    return false;
}
