#pragma once
#include <future>
#include <thread>
namespace hyperdsp::ui {
template<class T>
inline void retain_ui_future(const std::shared_future<T>& future) noexcept {
    try{std::thread([future]{future.wait();}).detach();}catch(...){}
}
}
