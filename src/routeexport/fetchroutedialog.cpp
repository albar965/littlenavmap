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

#include "routeexport/fetchroutedialog.h"

#include "exception.h"
#include "gui/errorhandler.h"
#include "gui/linktooltiphandler.h"
#include "options/optiondata.h"
#include "ui_fetchroutedialog.h"

#include "atools.h"
#include "common/constants.h"
#include "fs/pln/flightplan.h"
#include "gui/dialog.h"
#include "gui/helphandler.h"
#include "gui/widgetstate.h"
#include "app/navapp.h"
#include "route/routecontroller.h"
#include "routestring/routestringreader.h"
#include "settings/settings.h"
#include "util/htmlbuilder.h"
#include "util/httpdownloader.h"
#include "util/xmlstreamreader.h"
#include "zip/gzip.h"

#include <QPushButton>
#include <QTimer>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QStringBuilder>

using atools::util::HttpDownloader;
namespace apln = atools::fs::pln;

FetchRouteDialog::FetchRouteDialog(QWidget *parent) :
  QDialog(parent),
  ui(new Ui::FetchRouteDialog)
{
  setWindowFlag(Qt::WindowContextHelpButtonHint, false);

  setWindowModality(Qt::ApplicationModal);
  ui->setupUi(this);

  // Allow user to override URL
  fetcherUrl = atools::settings::Settings::instance().valueStr(lnm::ROUTE_EXPORT_SIMBRIEF_FETCHER_URL,
                                                               "https://www.simbrief.com/api/xml.fetcher.php");

  downloader = new HttpDownloader(this);
  flightplan = new apln::Flightplan;

  // Connect signals ============================================
  connect(downloader, &HttpDownloader::downloadFailed, this, &FetchRouteDialog::downloadFailed);
  connect(downloader, &HttpDownloader::downloadFinished, this, &FetchRouteDialog::downloadFinished);
  connect(downloader, &HttpDownloader::downloadSslErrors, this, &FetchRouteDialog::downloadSslErrors);
  connect(ui->buttonBox, &QDialogButtonBox::clicked, this, &FetchRouteDialog::buttonBoxClicked);
  connect(ui->lineEditLogin, &QLineEdit::textChanged, this, &FetchRouteDialog::updateButtonStates);

  // Change button texts and tooltips ============================================
  ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("&Download Flight Plan"));
  ui->buttonBox->button(QDialogButtonBox::Ok)->setToolTip(tr("Connect to SimBrief and download flight plan information"));

  ui->buttonBox->button(QDialogButtonBox::Yes)->setText(tr("Create &Flight Plan"));
  ui->buttonBox->button(QDialogButtonBox::Yes)->setToolTip(tr("Create flight plan from downloaded information"));

  ui->buttonBox->button(QDialogButtonBox::YesToAll)->setText(tr("Open in &Route Description"));
  ui->buttonBox->button(QDialogButtonBox::YesToAll)->setToolTip(tr("Open flight plan in route description dialog for\n"
                                                                   "refinement or corrections."));

  linkTooltipHandler = new atools::gui::LinkTooltipHandler(this);
  linkTooltipHandler->setShowTooltips(OptionData::instance().getFlags().testFlag(opts::ENABLE_TOOLTIPS_LINK));
  linkTooltipHandler->addWidget(ui->labelHeader);

  restoreState();
}

FetchRouteDialog::~FetchRouteDialog()
{
  saveState();
  delete downloader;
  delete flightplan;
  delete linkTooltipHandler;
  delete ui;
}

void FetchRouteDialog::buttonBoxClicked(QAbstractButton *button)
{
  if(button == ui->buttonBox->button(QDialogButtonBox::Ok))
  {
    // Start download but do not close dialog
    startDownload();
    updateButtonStates();
  }
  else if(button == ui->buttonBox->button(QDialogButtonBox::Yes))
  {
    // Close dialog and use flight plan
    saveState();
    QDialog::accept();

    // Use always IFR for SimBrief plans
    flightplan->setFlightplanType(apln::IFR);

    // Do not adjust altitude and do not correct an invalid profile
    emit routeNewFromFlightplan(*flightplan, false /* adjustAltitude */, true /* changed */, false /* undo */, false /* correctProfile */);
  }
  else if(button == ui->buttonBox->button(QDialogButtonBox::YesToAll))
  {
    // Close dialog and show route description dialog
    saveState();
    QDialog::accept();
    emit routeNewFromString(routeString);
  }
  else if(button == ui->buttonBox->button(QDialogButtonBox::Cancel))
  {
    // Stop all and close
    saveState();
    downloader->cancelDownload();
    updateButtonStates();
    QDialog::reject();
  }
  else if(button == ui->buttonBox->button(QDialogButtonBox::Help))
    // Show help but do not close
    atools::gui::HelpHandler::openHelpUrlWeb(parentWidget(), lnm::helpOnlineUrl % "SENDSIMBRIEF.html", lnm::helpLanguageOnline());
}

void FetchRouteDialog::updateButtonStates()
{
  if(downloader->isDownloading())
  {
    ui->buttonBox->button(QDialogButtonBox::Ok)->setDisabled(true); // Download
    ui->buttonBox->button(QDialogButtonBox::Yes)->setDisabled(true); // Create plan
    ui->buttonBox->button(QDialogButtonBox::YesToAll)->setDisabled(true); // Pass to route description
  }
  else
  {
    ui->buttonBox->button(QDialogButtonBox::Ok)->setDisabled(ui->lineEditLogin->text().isEmpty()); // Download
    ui->buttonBox->button(QDialogButtonBox::Yes)->setDisabled(flightplan->isEmpty()); // Create plan
    ui->buttonBox->button(QDialogButtonBox::YesToAll)->setDisabled(routeString.isEmpty()); // Pass to route description
  }
}

void FetchRouteDialog::restoreState()
{
  atools::gui::WidgetState state(lnm::FETCH_SIMBRIEF_DIALOG);
  state.setDialogOptions(true /* position */, true /* size */);
  state.restore({this, ui->comboBoxLoginType, ui->lineEditLogin});
  updateButtonStates();
}

void FetchRouteDialog::saveState() const
{
  atools::gui::WidgetState state(lnm::FETCH_SIMBRIEF_DIALOG);
  state.setDialogOptions(true /* position */, true /* size */);
  state.save({this, ui->comboBoxLoginType, ui->lineEditLogin});
}

void FetchRouteDialog::startDownload()
{
  ui->textEditResult->setText(tr("Downloading flight plan ..."));
  // Fetching OFP (for LNM: fetch flight plan):
  // https://forum.navigraph.com/t/fetching-a-users-latest-ofp-data/5297
  // Example with user id: https://www.simbrief.com/api/xml.fetcher.php?userid=99999
  // Example with username: https://www.simbrief.com/api/xml.fetcher.php?username=LOGINNAME
  // Example with username: https://www.simbrief.com/api/xml.fetcher.php?username=LOGINNAME

  QUrlQuery query;
  query.addQueryItem(ui->comboBoxLoginType->currentIndex() == 0 ? "username" : "userid", ui->lineEditLogin->text());

  QUrl url(fetcherUrl);
  url.setQuery(query);

#ifdef DEBUG_INFORMATION
  qDebug() << Q_FUNC_INFO << "Encoded full URL" << url.toEncoded();
#endif

  {
    // Remove user information and log encoded query
    QUrlQuery queryLog;
    queryLog.addQueryItem(ui->comboBoxLoginType->currentIndex() == 0 ? "username" : "userid", "XXXXX");

    QUrl urlLog(fetcherUrl);
    urlLog.setQuery(queryLog);

    qDebug() << Q_FUNC_INFO << "Encoded URL" << urlLog.toEncoded();
  }

  // Encode to replace spaces with %20
  downloader->setUrl(url.toEncoded());
  downloader->startDownload();
}

void FetchRouteDialog::downloadFinished(const QByteArray& data, QString)
{
  qDebug() << Q_FUNC_INFO;

  routeString.clear();
  flightplan->clearAll();

  // Read downloaded XML ==================================================================
  try
  {
    atools::util::XmlStreamReader xmlStream(atools::zip::gzipDecompressIf(data, Q_FUNC_INFO));

    QString departure, departureRunway, destination, destinationRunway, alternate, route;
    xmlStream.readUntilElement("OFP");

    // http://www.simbrief.com/ofp/flightplans/xml/1681767414_1A4303D4A7.xml
    // . ...
    // . <origin>
    // .   <icao_code>EDDF</icao_code>
    // .   <iata_code>FRA</iata_code>
    // .   <faa_code/>
    // .   <plan_rwy>22R</plan_rwy>
    // . ...
    // . <destination>
    // .   <icao_code>LIRF</icao_code>
    // .   <iata_code>FCO</iata_code>
    // .   <faa_code/>
    // .   <elevation>14</elevation>
    // .   <pos_lat>41.800278</pos_lat>
    // .   <pos_long>12.238889</pos_long>
    // .    <plan_rwy>04R</plan_rwy>
    // . ...
    // . <alternate>
    // .   <icao_code>LIRN</icao_code>
    // .   <iata_code>NAP</iata_code>
    // . ...
    // .   <atc>
    // .     <flightplan_text>(FPL-N275SB-IS ...
    // .  LIRR0101 PER/C RMK/TCAS)</flightplan_text>
    // .     <route>N0418F330 ANEK1F ANEKI Y163 NATOR N850 TRA UP131 RESIA DCT IDREK DCT BAGNO DCT GAVRA DCT RITEB RITE3R</route>
    // .     <route_ifps>N0418F330 ANEKI1F ANEKI Y163 NATOR N850 TRA UP131 RESIA DCT IDREK DCT BAGNO DCT GAVRA DCT RITEB RITEB3R</route_ifps>
    // .     <callsign>N275SB</callsign>
    // .     <initial_spd>0418</initial_spd>
    // .     <initial_spd_unit>N</initial_spd_unit>
    // .     <initial_alt>330</initial_alt>
    // .     <initial_alt_unit>F</initial_alt_unit>
    // . ...
    while(xmlStream.readNextStartElement())
    {
      // Read route elements if needed ======================================================
      if(xmlStream.name() == QStringLiteral("origin"))
      {
        while(xmlStream.readNextStartElement())
        {
          if(xmlStream.name() == QStringLiteral("icao_code"))
            departure = xmlStream.readElementTextStr();
          else if(xmlStream.name() == QStringLiteral("plan_rwy"))
            departureRunway = xmlStream.readElementTextStr();
          else
            xmlStream.skipCurrentElement(false /* warn */);
        }
      }
      else if(xmlStream.name() == QStringLiteral("destination"))
      {
        while(xmlStream.readNextStartElement())
        {
          if(xmlStream.name() == QStringLiteral("icao_code"))
            destination = xmlStream.readElementTextStr();
          else if(xmlStream.name() == QStringLiteral("plan_rwy"))
            destinationRunway = xmlStream.readElementTextStr();
          else
            xmlStream.skipCurrentElement(false /* warn */);
        }
      }
      else if(xmlStream.name() == QStringLiteral("alternate"))
      {
        while(xmlStream.readNextStartElement())
        {
          if(xmlStream.name() == QStringLiteral("icao_code"))
            alternate = xmlStream.readElementTextStr();
          else
            xmlStream.skipCurrentElement(false /* warn */);
        }
      }
      else if(xmlStream.name() == QStringLiteral("atc"))
      {
        while(xmlStream.readNextStartElement())
        {
          if(xmlStream.name() == QStringLiteral("route"))
            route = xmlStream.readElementTextStr();
          else
            xmlStream.skipCurrentElement(false /* warn */);
        }
      }
      else
        xmlStream.skipCurrentElement(false /* warn */);
    }

    // Join plan elements to route string =============================

    // SimBrief sometimes reports a departure or arrival alternate - clear these
    if(alternate == departure || alternate == destination)
      alternate.clear();

    routeString = departure % (departureRunway.isEmpty() ? QString() : '/' % departureRunway) % ' ' %
                  route % ' ' %
                  destination % (destinationRunway.isEmpty() ? QString() : '/' % destinationRunway) % ' ' % alternate;

    // Read string to flight plan
    RouteStringReader routeStringReader(NavApp::getRouteController()->getFlightplanEntryBuilder());
    bool ok = routeStringReader.createRouteFromString(routeString, rs::SIMBRIEF_READ_DEFAULTS, flightplan);

    // Assign runways to procedures ====================================================
    QHash<QString, QString>& properties = flightplan->getProperties();
    if(!departureRunway.isEmpty())
    {
      // Assign to SID - wrong runways will be replaced
      if(!properties.value(apln::SID).isEmpty())
        properties.insert(apln::SID_RW, departureRunway);
      else
      {
        // Use as start parking - position will be calculated automatically when reading flight plan
        flightplan->setDepartureParkingName(departureRunway);
        flightplan->setDepartureParkingType(apln::RUNWAY);
      }
    }

    if(!destinationRunway.isEmpty())
      // Assign to STAR - wrong runways will be replaced
      properties.insert(apln::STAR_RW, destinationRunway);

    QString message(tr("<p>Flight successfully downloaded. Reading of route description %1.").arg(ok ? tr("successful") : tr("failed")));

    // Add any information/warning/error messages from parsing
    message.append(tr("<p>"));
    const QStringList messages = routeStringReader.getAllMessages();
    if(!messages.isEmpty())
      message.append(messages.join("<br/>"));
    message.append(tr("</p>"));

    if(!ok)
      // Parsing failed clear plan
      flightplan->clearAll();

    ui->textEditResult->setText(message);

    qDebug() << Q_FUNC_INFO << "departure" << departure << "departureRunway" << departureRunway
             << "destination" << destination << "destinationRunway" << destinationRunway
             << "alternate" << alternate << "route" << route;

#ifdef DEBUG_INFORMATION
    qDebug() << Q_FUNC_INFO << *flightplan;
#endif
  }
  catch(atools::Exception& e)
  {
    atools::gui::ErrorHandler(this).handleException(e);
  }
  catch(...)
  {
    atools::gui::ErrorHandler(this).handleUnknownException();
  }

  // Have to update states in event queue since isDownloading is still set while in this method
  QTimer::singleShot(0, this, &FetchRouteDialog::updateButtonStates);
}

void FetchRouteDialog::downloadFailed(const QString& error, int errorCode, QString downloadUrl)
{
  qDebug() << Q_FUNC_INFO;
  QString message = atools::util::HtmlBuilder::errorMessage(tr("Download of SimBrief flight plan failed."));

  ui->textEditResult->setText(tr("<p>%1</p>"
                                   "<p>URL: &quot;%2&quot;</p>"
                                     "<p>Error: %3 (%4)</p>"
                                       "<p>Did you log into SimBrief and generate a flight plan?</p>"
                                         "<p>Is your Pilot ID or Username correct?</p>").
                              arg(message, downloadUrl, error).arg(errorCode));

  // Have to update states in event queue since isDownloading is still set while in this method
  QTimer::singleShot(0, this, &FetchRouteDialog::updateButtonStates);
}

void FetchRouteDialog::downloadSslErrors(const QStringList& errors, const QString& downloadUrl)
{
  qDebug() << Q_FUNC_INFO;

  int result = atools::gui::Dialog(this).
               showQuestionMsgBox(lnm::ACTIONS_SHOW_SSL_WARNING_SIMBRIEF,
                                  tr("<p>Errors while trying to establish an encrypted connection to SimBrief:</p>"
                                       "<p>URL: %1</p>"
                                         "<p>Error messages:<br/>%2</p>"
                                           "<p>Continue?</p>").
                                  arg(downloadUrl, atools::strJoin(errors, tr("<br/>"))),
                                  tr("Do not &show this again and ignore errors."),
                                  QMessageBox::Cancel | QMessageBox::Yes,
                                  QMessageBox::Cancel, QMessageBox::Yes);

  downloader->setIgnoreSslErrors(result == QMessageBox::Yes);

  QTimer::singleShot(0, this, &FetchRouteDialog::updateButtonStates);
}
