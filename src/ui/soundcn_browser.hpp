#pragma once
#include <QString>
#include <functional>
class QWidget;
namespace hyperdsp {void open_soundcn_browser(QWidget* parent,std::function<void(const QString&)> assign);}
