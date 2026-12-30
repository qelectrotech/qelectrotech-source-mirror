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
#ifndef QET_MAIN_WINDOW_H
#define QET_MAIN_WINDOW_H
#include <QMainWindow>
#include <QHash>
/**
	This is the base class for the main top-level windows within
	QElectroTech.
*/
class QETMainWindow : public QMainWindow {
	Q_OBJECT
	
	// constructor, destructor
	public:
	QETMainWindow(QWidget * = nullptr, Qt::WindowFlags = Qt::Widget);
	~QETMainWindow() override;

	static bool refuseCloseWhileModal(QEvent *e);
	
	// methods
	protected:
	void initCommonActions();
	void initCommonMenus();
	void insertMenu(QMenu *, QMenu *, bool = true);
	QAction *actionForMenu(QMenu *);
	
	protected:
	void activateMenuBar();
	bool event(QEvent *) override;
	QMenu *createPopupMenu() override;
	void dragEnterEvent(QDragEnterEvent *e) override;
	void dropEvent(QDropEvent *e) override;
	virtual void firstActivation(QEvent *);
	
	// slots
	public slots:
	void toggleFullScreen();
	void updateFullScreenAction();
	void checkToolbarsmenu();
	
	// attributes
	protected:
	QAction *configure_action_;              ///< Launch the QElectroTech configuration dialog
	QAction *customize_action_;              ///< Launch the Customise window (toolbars, keys, gestures)
	QAction *workflow_action_;               ///< Launch the Workflow window
	QAction *export_config_action_;          ///< Save the settings to a file
	QAction *import_config_action_;          ///< Replace the settings with a saved file
	QAction *fullscreen_action_;             ///< Toggle full screen
	QAction *whatsthis_action_;              ///< Toggle "What's this" mode
	QAction *about_qet_;                     ///< Launch the "About QElectroTech" dialog
	QAction *manual_online_;                 ///< Launch browser on QElectroTech online manual
	QAction *youtube_;                       ///< Launch browser on QElectroTech Youtube channel
	QAction *upgrade_;                       ///< Launch browser on QElectroTech Windows Nightly builds
	QAction *upgrade_M;                      ///< Launch browser on QElectroTech MAC_OS_X builds
	QAction *donate_;                        ///< Launch browser to donate link
	QAction *about_qt_;                      ///< launch the "About Qt" dialog
	QAction *diagnostics_action_;            ///< Open the diagnostics report dialog (discussion #644, step 5)
	QAction *connect_ai_;                    ///< Show how to connect an AI assistant (MCP server)
	QMenu *settings_menu_;                   ///< Settings menu
	QMenu *help_menu_;                       ///< Help menu
	QMenu *display_toolbars_;                ///< Show/hide toolbars/docks
	QHash<QMenu *, QAction *> menu_actions_; ///< Store actions retrieved when inserting menus
	bool first_activation_;                  ///< Used to detect whether the window is activated for the first time
};
#endif
