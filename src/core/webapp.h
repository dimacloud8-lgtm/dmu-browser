#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

namespace dmu::webapp {

// A web application is a site opened in its own window without tabs and toolbar, with its own profile (cookies,
// storage) and a shortcut. Everything here is platform independent text/URL logic; the shortcut is made by the window.

// Only web pages can become applications.
bool isInstallable(const QUrl &url);

// "app-example-com-1a2b3c": valid profile name (<= 32 chars) derived from the origin, so the same site always gets
// the same profile and different sites never share one.
QString makeProfileName(const QUrl &url);

// Command line of the shortcut (without the executable): { "--profile=…", "--app=<url>" }.
QStringList launchArguments(const QUrl &url);

// The same registrable site (links inside the application stay in it; other sites open in the normal browser).
bool sameSite(const QUrl &a, const QUrl &b);

// File-name safe version of an application name ("" -> "Застосунок").
QString sanitizeFileName(const QString &name);

// Linux/freedesktop launcher text.
QString desktopEntry(const QString &name, const QString &executable, const QStringList &arguments, const QString &icon);

// PowerShell script that creates a Windows .lnk with arguments; all values are escaped as literals.
QString powershellShortcutScript(const QString &linkPath, const QString &executable, const QStringList &arguments,
                                 const QString &icon, const QString &description);

} // namespace dmu::webapp
