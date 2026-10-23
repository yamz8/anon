#pragma once

#include <QStringList>

// Commands that need no display, for scripts and agents: anon check, anon run,
// and anon skill.
bool isCliCommand(const QString &word);
QString cliSummary();
int runCli(const QStringList &arguments);
