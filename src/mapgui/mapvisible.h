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

#ifndef MAPVISIBLEOBJECTSTATUS_H
#define MAPVISIBLEOBJECTSTATUS_H

#include <QCoreApplication>

class MapPaintLayer;

/* Update the shown map object types depending on action status (toolbar or menu) */
class MapVisible
{

  Q_DECLARE_TR_FUNCTIONS(MapVisible)

public:
  MapVisible(MapPaintLayer *paintLayerParam);

  /* Update the visible objects indication in the status bar and probably show error messages. */
  void updateVisibleObjectsStatusBar();

private:
  MapPaintLayer *paintLayer;
};

#endif // MAPVISIBLEOBJECTSTATUS_H
