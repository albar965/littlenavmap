/*****************************************************************************
* Copyright 2015-2026 Alexander Barthel alex@littlenavmap.org
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*****************************************************************************/

#include "common/dirtool.h"

#include "app/navapp.h"
#include "atools.h"
#include "common/constants.h"
#include "gui/dialog.h"
#include "gui/mainwindow.h"
#include "gui/messagebox.h"
#include "options/optionsdialog.h"
#include "settings/settings.h"

#include <QDir>
#include <QDebug>
#include <QUrl>
#include <QStringBuilder>

DirTool::DirTool(QWidget *parent, const QString& base, const QString& appName, const QString& settingsKeyPrefix)
  : parentWidget(parent), documentsDir(base), settingsPrefix(settingsKeyPrefix)
{
  documentsDir = base;
  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  applicationDir = tr("%1 Files").arg(appName);

  // #ifndef QT_NO_DEBUG
  // applicationDir += " - DEBUG";
  // #endif

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  flightplanDir = tr("Flight Plans");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  perfDir = tr("Aircraft Performance");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  layoutDir = tr("Window Layouts");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  airspaceDir = tr("User Airspaces");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  globeDir = tr("GLOBE Elevation Data");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  airportsDir = tr("Airports");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  mapThemesDir = tr("Map Themes");

  /*: Default folder name which might be created initially by program.
   * Change only once. Otherwise program might suggest the user to create the new folders again */
  mapMarkerDir = tr("Map Markers");
}

void DirTool::run(bool manual, bool& created)
{
  QString message;

  message.append(tr("<p style='white-space:pre'>"
                      "<b>Little Navmap can create a recommended directory structure "
                        "to store all your files<br/>in your documents folder.</b></p>"
                        "<p>The following folders will be created:</p>"
                          "<p><b>%1</b><br/>"
                          "Top level directory for all files of Little Navmap "
                          "containing the following sub-directories:</p>").
                 arg(atools::nativeCleanPath(documentsDir % atools::SEP % applicationDir)));

  if(manual)
    message.append(tr("<p>One or more of these directories are missing.</p>"));

  // Show list of folders and comment =========
  message.append(tr("<ul>"));
  message.append(tr("<li><b>%1</b><br/>For flight plans in Little Navmap's own format <code>.lnmpln</code></li>").arg(flightplanDir));
  message.append(tr("<li><b>%1</b><br/>Directory for aircraft performance files (<code>.lnmperf</code>)</li>").arg(perfDir));
  message.append(tr("<li><b>%1</b><br/>Folder to store map markers like range rings and "
                      "measurement lines (<code>.lnmmarker</code>)</li>").arg(mapMarkerDir));
  message.append(tr("<li><b>%1</b><br/>For saved window layouts (<code>.lnmlayout</code>)</li>").arg(layoutDir));
  message.append(tr("<li><b>%1</b><br/>A place to store PDF, text, image or other files that are linked in the Airport information").
                 arg(airportsDir));
  message.append(tr("<li><b>%1</b><br/>User defined airspaces in OpenAir format</li>").arg(airspaceDir));
  message.append(tr("<li><b>%1</b><br/>A place for the GLOBE data used by the flight plan elevation profile</li>").arg(globeDir));
  message.append(tr("<li><b>%1</b><br/>Folder to store additional map themes</li>").arg(mapThemesDir));
  message.append(tr("</li></ul>"));
  message.append(tr("<p>This step is optional.</p>"));
  message.append(tr("<p>Should Little Navmap create these directories now?</p>"));

  created = false;

  // Save "do not again" checkbox state only if called automatically
  atools::gui::MessageBox box(parentWidget, QCoreApplication::applicationName(),
                              manual ? QStringLiteral() : settingsPrefix,
                              manual ? QStringLiteral() : QObject::tr("Do not &show this dialog again."));
  box.setMessage(message);
  box.setIcon(QMessageBox::Question);
  box.setHelpUrl(lnm::helpOnlineInstallDirUrl, lnm::helpLanguageOnline());

  if(box.exec() == QDialogButtonBox::Yes)
  {
    qDebug() << Q_FUNC_INFO;
    createAllDirs();

    if(!errors.isEmpty())
      atools::gui::Dialog::warning(parentWidget, tr("Errors creating directory structure:\n%1").arg(errors.join("\n")));
    else
    {
      updateOptions();
      created = true;
    }
  }
}

void DirTool::runIfMissing(bool manual, bool& complete, bool& created)
{
  complete = hasAllDirs();
  created = false;

  qDebug() << Q_FUNC_INFO << "complete" << complete;

  if(!complete)
    run(manual, created);
}

QString DirTool::getApplicationDir() const
{
  return atools::nativeCleanPath(QFileInfo(documentsDir % atools::SEP % applicationDir).absoluteFilePath());
}

bool DirTool::createAllDirs()
{
  errors.clear();

  mkdirBase();
  mkdir(flightplanDir);
  mkdir(perfDir);
  mkdir(layoutDir);
  mkdir(airspaceDir);
  mkdir(airportsDir);
  mkdir(globeDir);
  mkdir(globeDir % atools::SEP % "all10");
  mkdir(mapThemesDir);
  mkdir(mapMarkerDir);

  return errors.isEmpty();
}

void DirTool::mkdir(const QString& dir)
{
  QFileInfo fi(documentsDir % atools::SEP % applicationDir % atools::SEP % dir);
  if(!fi.exists())
  {
    if(!QDir(documentsDir % atools::SEP % applicationDir).mkdir(dir))
      errors.append(tr("Cannot create directory \"%1\"").arg(fi.filePath()));
  }
  else
  {
    if(fi.isFile())
      errors.append(tr("Cannot create directory \"%1\". File with same name already exists.").
                    arg(atools::nativeCleanPath(fi.filePath())));
  }
}

void DirTool::mkdirBase()
{
  QFileInfo fi(documentsDir % atools::SEP % applicationDir);
  if(!fi.exists())
  {
    if(!QDir(documentsDir).mkdir(applicationDir))
      errors.append(tr("Cannot create directory \"%1\"").arg(atools::nativeCleanPath(fi.filePath())));
  }
  else
  {
    if(fi.isFile())
      errors.append(tr("Cannot create directory \"%1\". File with same name already exists.").arg(fi.filePath()));
  }
}

bool DirTool::hasDir(const QString& dir)
{
  return atools::checkDir(Q_FUNC_INFO, d(dir), true /* warn */);
}

QString DirTool::d(const QString& dir)
{
  return atools::nativeCleanPath(documentsDir % atools::SEP % applicationDir % atools::SEP % dir);
}

bool DirTool::hasAllDirs()
{
  return hasDir(flightplanDir) && hasDir(perfDir) && hasDir(layoutDir) && hasDir(airspaceDir) && hasDir(globeDir) && hasDir(airportsDir) &&
         hasDir(mapThemesDir) && hasDir(mapMarkerDir);
}

void DirTool::updateOptions()
{
  // Some options have to be updated if file dialog settingsPrefix or line edit widget name changes
  atools::settings::Settings& settings = atools::settings::Settings::instance();

  // File dialog default locations
  settings.setValue(lnm::ROUTE_LNMPLN_EXPORTDIR, d(flightplanDir)); // Generated key used by file dialog and multiexport
  settings.setValue("AircraftPerformance/FileDialogDir", d(perfDir)); // Generated key used by file dialog
  settings.setValue("WindowLayout/FileDialogDir", d(layoutDir)); // Generated key used by file dialog
  settings.setValue("Map/MarkersFileDialogDir", d(mapMarkerDir)); // Generated key used by file dialog

  // Airspaces
  settings.setValue("Database/AirspaceConfig_lineEditAirspacePath", d(airspaceDir)); // Line edit generated by WidgetState
  settings.setValue(lnm::DATABASE_USER_AIRSPACE_PATH, d(airspaceDir)); // Generated key used by file dialog
  atools::settings::Settings::syncSettings();

  // Set default and actual path for LNMPLN multiexport option - also uses nm::ROUTE_LNMPLN_EXPORTDIR above as default
  NavApp::getMainWindow()->setLnmplnExportDir(d(flightplanDir));

  // GLOBE data - file dialog uses path from line edit
  OptionsDialog *optionsDialog = NavApp::getOptionsDialog();
  if(optionsDialog != nullptr)
  {
    optionsDialog->setCacheOfflineDataPath(d(globeDir));

    // Map themes folder - file dialog uses path from line edit
    optionsDialog->setCacheMapThemeDir(d(mapThemesDir));
  }
}
