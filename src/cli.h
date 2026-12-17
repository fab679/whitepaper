#pragma once

#include <QStringList>

// Commands that need no window, for scripts and agents: export, check, skill.
// Needs a QGuiApplication (fonts), not a display: main() runs it offscreen.
namespace Cli {

bool isCommand(const QStringList &arguments);
int run(const QStringList &arguments);

} // namespace Cli
