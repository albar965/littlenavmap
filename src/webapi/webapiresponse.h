/*****************************************************************************
* Copyright 2015-2025 Alexander Barthel alex@littlenavmap.org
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

#ifndef WEBAPIRESPONSE_H
#define WEBAPIRESPONSE_H

#include <QByteArray>
#include <QMultiMap>

/**
 * @brief Generic WebApiResponse POD object
 */
class WebApiResponse
{
public:
  int status = 500; // Overwritten by all actions
  QMultiMap<QByteArray, QByteArray> headers;
  QByteArray body;
};

#endif // WEBAPIRESPONSE_H
