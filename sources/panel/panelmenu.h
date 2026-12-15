/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef PANELMENU_H
#define PANELMENU_H

#include "paneldata.h"

#include <QMenu>
#include <QPointer>

class Diagram;
class PanelCheckDock;
class QGraphicsObject;
class QETDiagramEditor;
class QetShapeItem;

/**
	@brief The menu "Cabinet layout" of the diagram editor: the 2D
	mounting layout of a control cabinet on an ordinary folio.

	1. Insert a mounting surface of its real size, drawn to scale.
	2. Put DIN rails and cable ducts on it (or a grid of both).
	3. Place the devices of the schematic on it as rectangles of their
	   size, and the terminal strips of the project.
	4. Cut-outs and keep-out areas.
	5. Look at the holes (drilling view) and export one DXF per surface.
	6. Check the layout (side panel) and export the wire list.
	7. Look at the layout in 3D and export it as glTF; a device may be
	   shown with a STEP file the user assigns to it.
	8. Work out the heat balance of the enclosure.

	"Build cabinet layout..." leads through these steps.
*/
class PanelMenu : public QMenu
{
	Q_OBJECT

	public:
		explicit PanelMenu(QETDiagramEditor *editor);
		~PanelMenu() override;

	private:
		Diagram *diagram() const;
		QetShapeItem *targetSurface(Diagram *d) const;
		void updateActions();
		void insertSurface();
		void insertProfile(PanelData::Role role);
		void insertGrid();
		void insertCutout();
		void insertKeepout();
		void placeDevices();
		void placeTerminalStrips();
		void toggleHoleView(bool on);
		void refreshHoleView();
		void exportDxf();
		void buildAssistant();
		void showCheck();
		void exportWireList();
		void show3D();
		void assignModel();
		void showHeatBalance();

		QETDiagramEditor *m_editor = nullptr;
		QList<QAction *> m_edit_actions;
		QAction *m_hole_view = nullptr;
		QPointer<Diagram> m_overlay_diagram;
		QPointer<QGraphicsObject> m_overlay;
		QPointer<PanelCheckDock> m_check_dock;
};

#endif // PANELMENU_H
