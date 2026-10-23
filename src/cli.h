#pragma once

#include <QStringList>

// Commands that need no display, for scripts and agents: check, sites,
// render and skill. Follows Hype's command line (MIT, David Heinemeier Hansson).
bool isCliCommand(const QString &word);
QString cliSummary();
int runCli(const QStringList &arguments);
