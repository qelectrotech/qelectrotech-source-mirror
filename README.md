![](logo.png)


# QElectroTech

### What it is

QElectroTech, or QET in short, is a libre and open source desktop application to create diagrams and schematics.
The software is primarily intended to create electrical documentation but it can also be used to draw any kinds of diagrams, such as those made in pneumatics, hydraulics, process industries, electronics...
Generally speaking, QET is a **CAD/CAE editor focusing on schematics drawing features**.

This means that there are no embedded simulating or calculating functionalities and it is not planned to implement them.

The main goal of the developers is to provide a libre, easy to use and effective software for **schematics drawing purposes**.

### Version

The current stable version is 0.100 and was released on 2026.01.25.
Once it has been officially released, the stable version is always frozen and is no longer developed.

New functionalities, bug and issue fixings are further made in the development version (currently 0.100.1 or 0.200.0 if based on new Qt6 port), which can also be [downloaded](https://qelectrotech.org/download.php).

Users who want to test and take benefits from the last software implementations should use the development version. But... use it at your own risk, since things are sometimes broken or only partially implemented until they are done!

### License

The software is licensed under [GNU/GPL](https://www.gnu.org/licenses/old-licenses/gpl-2.0.en.html).
You are free to use, copy, modify and redistribute it under the terms of the license.

Like many other open source software, QElectroTech is provided as is, without any warranty.

### Code signing policy

The Windows MSI installer of QElectroTech is digitally signed.

Free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org).

See the [code signing policy](CODE_SIGNING_POLICY.md) (what is signed, who approves it, privacy).

### Trademarks

EPLAN, EPLAN Data Portal, FluidSIM, sPlan and WSCAD, and the names of manufacturers whose part data can be imported, are trademarks or registered trademarks of their respective owners. They are named only to say which files QElectroTech can read. QElectroTech is not affiliated with, endorsed or sponsored by any of them. The imports read the files by their published or observed format; no code of these products is included.

### Development / technical choices

The development follows the classical way of free and open source software: the source code, written by a community of users, is freely accessible.
*    Get sources and sub-modules
```txt
git clone --recursive https://github.com/qelectrotech/qelectrotech-source-mirror.git
```

Here are the technical choices made for the software development:

*   Integrated development environment: [Qt Framework](https://www.qt.io/ide/)
*   Libraries: Qt 6.x
*   [KF6 Framework](https://github.com/KDE)
    [Cmake](https://cmake.org/install/)
    [kcoreaddons](https://invent.kde.org/frameworks/kcoreaddons)
    [kwidgetsaddons](https://invent.kde.org/frameworks/kwidgetsaddons).
*   Coding language: [C++](https://en.wikipedia.org/wiki/C%2B%2B)
*   GUI translations: [Qt Linguist](http://doc.qt.io/qt-6/qtlinguist-index.html)
*   Version control: [GIT](https://github.com/qelectrotech/qelectrotech-source-mirror.git)
*   Doxygen documentation :[Doxygen](https://download.qelectrotech.org/qet/doxygen/html/)
*   QtCreator qch doxygen :[QElectroTech.qch](https://download.qelectrotech.org/qet/doxygen/QElectroTech.qch)
*   File format for projects, elements and titleblocks: [XML](http://www.w3schools.com/xml/xml_whatis.asp)
*   Main development platform: [GNU/Linux](http://getgnulinux.org/en/linux/)
*   Targeted platforms: Windows, GNU/Linux, Mac OS X, BSDs
*   [Forum](https://qelectrotech.org/forum/index.php)
*   [Wiki](https://qelectrotech.org/wiki_new/)
*   [Mantis_bugtracker](https://qelectrotech.org/bugtracker/my_view_page.php)

If you wish to be informed of the latest developments, browse the [archive](https://listengine.tuxfamily.org/lists.tuxfamily.org/qet/) of the project mailing list where all commits (changes) are registered. This archive is publicly available, you don't need any account to access it.


# Features

QElectroTech is a free and open source software.
No need to worry about restrictive licensing, privacy violation or dependency on a company.
Zero cost and no licensing fees!
But you are welcome to make a donation to support the development

QElectroTech runs on the 3 most widespread operating systems for desktop computers in the world.
Files that were created on an OS can be edited on another OS without any conversion or restriction.
MS Windows users can even run the "ready-to-use" version of QElectroTech from an external medium with no need to install it on an access restricted computer.


Take advantage of the modern GUI

Toolbars and panels can be enabled/disabled, moved and displayed the way you want to work.
Panels can be stacked on each other (as tabs) or docked on the sides (as docks) or completely separated from the main window (as windows).
The GUI can fit to small or big screens, and even to multi-display configurations.
![](https://download.qelectrotech.org/qet/images-features/0030.png "GUI overview")


The GUI of QElectroTech is translated in 25 languages.
You only need to restart the application for the new selected language to take effect.
![](https://download.qelectrotech.org/qet/images-features/0040.png "Lang menu")

Create technical documentation in professional quality

Size, look and informations of the folios (sheets) are fully configurable.
You can set vertical and horizontal headers (printed rulers) individually on and off, set number of columns and rows, and set width/height of each column/row.

Titlebocks can be created and edited with the embedded titleblock editor to perfectly suit your needs.
Custom variables can be defined to display the informations you wish in the titleblock.
![](https://download.qelectrotech.org/qet/images-features/0055.png "Titleblock editor")

With only 2 mouse clicks you can add a full automatic generated table of content.
Changes in the documentation are updated on the fly.
![](https://download.qelectrotech.org/qet/images-features/0060.png "Table of content")

Choose from more than 8.200 symbols...
The embedded QET collection contains a rich library of electric, logic, pneumatic, hydraulic and fluid symbols.
The library grows at every new release thanks to an active user community.
![](https://download.qelectrotech.org/qet/images-features/0070.png "Collections")

...or create your own collection

The embedded element editor is a nice tool to create your own elements (symbols or anything else).
Your own elements are stored in the user collection.
![](https://download.qelectrotech.org/qet/images-features/0080.png "Element editor")

Quickly find what you need

All collections can quickly be searched with the integrated search engine.
Furthermore, the search request can be restricted to the folder of your choice.
![](https://download.qelectrotech.org/qet/images-features/0090.png "Search engine")

Easily draw complex schematics

To add an element on the drawing area, it only needs a drag & drop from the collection panel.
![](https://download.qelectrotech.org/qet/images-features/0102.png "Drag and drop")

Elements are automatically connected if they are aligned, or connected from point to point by pulling a conductor with the mouse.
![](https://download.qelectrotech.org/qet/images-features/0105.png "Conductor connections")

The path of every conductor can be modified by moving its handles with the mouse.
![](https://download.qelectrotech.org/qet/images-features/0107.png "Conductor handles")
And of course, you can accurately zoom with the mouse wheel over the drawing area to catch the smallest details.

Link elements together to create cross references

Several types of element can be linked together to display a cross reference text.
All types of cross references are automatically updated on the fly, you don't need to think about them if you make changes.
![](https://download.qelectrotech.org/qet/images-features/0112.png "Cross ref elements")
To speed up your work, linkable elements are easily searched and shown.
![](https://download.qelectrotech.org/qet/images-features/0115.png  "Cross ref search")


Export informations to a parts list
Informations of all elements in the project can be exported to a .csv file that can be read and edited by any spreadsheet application.
![](https://download.qelectrotech.org/qet/images-features/0122.png "Element informations")

This way, you can make your own parts list or bill of material using the full power of a spreadsheet program.
![](https://download.qelectrotech.org/qet/images-features/0125.png "Spreadsheet")
Print to pdf and/or export your work to images

Your whole documentation or only selected parts of it can be printed to a real printer or to a pdf file.
Alternatively, you can export to vector (svg) or pixel (png, jpg, bmp) format images.

### And much more:

*   open and edit several projects at the same time
*   import images (.bmp, .jpg, .png, .svg) in your diagrams
*   add basic shapes (lines, rectangles, ellipses, polygons) to your drawings
*   edit the thickness, the line style and the color of conductors
*   define some autonum patterns for conductors, symbols and folios
*   take advantage of the open xml standard of elements and projects to create custom tools
*   search and replace Widget (Ctrl + F) in entire project
*   conductors num can be exported to csv file.
*   ***

Nomenclature

A new nomenclature tool appears in the menu: project -> Add a nomenclature.
The nomenclature is presented in the form of a configurable table separated into two parts: the display (the form) and the content (the background).
- Display: the size and position of the table, the margins between text and the table cell, the alignment of the text in the cells and the font. The configuration of the table headers and the table itself are separate.
- Content: the information to display in the table and the order in which it should be displayed.

![](https://download.qelectrotech.org/qet/images_depeche_linuxfr/08/dialogue_nomenclature.png "nomenclature dialogue")

In order to speed up the establishment of a nomenclature, it is possible to export / import the display and content configurations separately. This is the "Configuration" part that can be seen in the photos above.

Behind the scenes, an SQLite database does the work, so setting up the content is nothing more or less than an SQL query created using a dialog (screenshot by right).
The SQL query is configured as follows (from top to bottom in the screenshot):
- “Available information”: the information to display;
- "Filter": filter the information (is not empty, is empty, contains, does not contain, is equal to, is not equal to) only one filter can be applied per information, it is not possible combine several;
- "Type of elements": allows you to filter on what type of element you want to obtain information.

At the bottom, a checkmark "SQL query" allows you to edit a personalized query, if the basic options are not sufficient.

When a nomenclature is too large to be contained in a single folio, it is possible to separate it on several folios, the tables of each folio are then linked together. When creating a nomenclature, this option is activated by default, which has the effect of adding the necessary number of folios, adding a table in each of them and linking them together.

Finally two buttons are available in the property panel:
- "Fit the table to the folio": positions and adjusts the size and determines the number of rows in the table in relation to the folio;
- "Apply geometry to all tables linked to this one": applies the three properties mentioned above to all linked tables in order to save time and maintain aesthetic consistency.

And to finish a table
![](https://download.qelectrotech.org/qet/images_depeche_linuxfr/08/tableau.png "table")


Summary

The old summary has been completely removed from the code in order to make room for the new one which is exactly the same as the nomenclature (a large amount of the code is common), with the exception of the SQL query (and its dialog to configure it) which offers specific information for editing a summary.

Export of the internal database

The database used by the nomenclature and the summary can be exported in a “.sqlite” file.
Currently this is irrelevant, as the function was created during development for debugging purposes, we left it.
Note that the database will become increasingly important in the future of Qet.


Export of the wiring list

In order to be able to use the wiring number printers more easily, the names of conductors can be exported in CSV format, the export respects the quantity of conductors in order to print the right quantity of numbers, for example a potential numbered 240 composed of 3 wires will give 6 × 240 (2 numbers per wire × 3 wires) in the CSV. 

Cabinet layout (2D and 3D)

The menu "Cabinet layout" draws the mounting layout of a control cabinet on an ordinary folio, to scale:
- a mounting surface (plate, door or wall) of its real size, with its zero point and sheet thickness;
- DIN rails (35 mm, EN 60715) and cable ducts, each with its row of fixing holes (tapped or through holes, spacing, end distance, one or two rows), or a grid of ducts and rails in one step;
- the devices of the schematic as rectangles of their size, taken from their informations `width_mm`, `height_mm` and `depth_mm` (custom informations of the symbol) or typed in the placing dialog, put side by side on the DIN rails, centred or, with a `rail_axis_mm` (from the top of the device to the middle of its rail clip), hung by their clip;
- the terminal strips of the project, as long as the widths of their terminals in the terminal strip editor add up to;
- cut-outs (round, tapped, rectangular, slot) and keep-out areas where no hole may be drilled.

A device screwed to the plate leaves the holes of a drilling pattern its symbol may hold (`<drillingpatterns>` in the element definition); a device on a DIN rail leaves none. The drilling view shows every hole over the layout, and "Export drilling patterns (DXF)" writes one DXF R12 file per mounting surface in millimetres from its zero point, with a layer per hole size. Every step is one undo step, a part's data are edited in the properties panel, and scripts reach the same functions (`qet.addPanelSurface`, `qet.addPanelGrid`, `qet.placePanelDevices`, `qet.placePanelTerminalStrip`, `qet.setShapePanel`, `qet.panelReport`, `qet.exportPanelDxf`).

"Build cabinet layout..." leads through these steps in one window that stays open beside the folio, and shows which are done. "Layout check" opens a side panel with what would stop the layout from being built as drawn: devices lying on each other, in a cable duct or beyond the surface, devices neither on a DIN rail nor with a drilling pattern, devices closer to their neighbours than the clearance of their data sheet (information `clearance_mm`), holes cutting into each other, and cable ducts filled to the limit (70 % by default, set in the panel). A click on a finding selects the part; devices and terminal strips of the project not on a layout yet are listed below.

The duct fill comes from the schematic: the devices of a surface that one potential joins are wired the shortest way through the ducts, each wire taking the square of its outer diameter against the room inside the duct. The outer diameters are the nominal ones of H05V-K and H07V-K single cores (0.5 to 240 mm²) from a manufacturer's data sheet; a wire without a cross-section, or with one not in that table, is listed but left out of the fill, with a warning. "Export wire list (CSV)" writes these wires with their cross-section, length and cut length (`qet.panelCheck`, `qet.panelWiring`, `qet.exportPanelWireList` for scripts).

The layout uses only what the project holds: no part data, drawings or files of manufacturers are shipped or fetched.

"Cabinet layout > 3D view..." shows the layout of the folio in 3D: the mounting surfaces with their holes, the DIN rails and ducts as boxes of their width and depth, the devices as boxes of their width, height and `depth_mm` (60 mm when none is given), standing on the DIN rail they are on. Drag to turn, right drag to move, wheel to zoom; a click selects the part on the folio. "Export glTF..." in that window, and `qet.exportPanel3D(folio, path)` in scripts, write the scene as a binary glTF file (`.glb`, in metres) for a 3D viewer or a CAD program.

"Assign STEP model..." gives the selected devices a STEP file the user chooses; its path is kept in the information `step_file`, relative to the project file. The 3D view then shows the device as that model, turned to fit its footprint. When that guess is wrong, the panel beside the 3D view aligns the model of the device clicked. A click on one of the three rings around it, its buttons or the keys X, Y and Z turn it by 90 degrees; dragging a ring turns it freely, snapping to 45 degrees between the dashed circles and to 5 degrees on the scale just outside the ring, as the rotate tool of Bambu Studio does. "Pick the front face" and "Place face on plate" (F) turn the face clicked to the front or onto the plate, and straighten a model exported askew. Ctrl + drag, the arrow keys or the fields shift it; Ctrl+Z and Ctrl+Y in the view take single steps back and forth. Apply keeps it in the informations `step_orientation` (a turn in steps of 90 degrees, such as `+x+z-y`: x of the layout is +x of the model, y is +z, z is -y) or `step_rotation` (any other turn: degrees about x, then y, then z of the layout) and `step_offset` (x, y, z in mm), as one undo step; without them the model is turned automatically, as before. Reading STEP needs [Open CASCADE](https://dev.opencascade.org) (7.6 or later, LGPL 2.1 with an exception), which is optional: CMake uses it when it finds it (`-DCMAKE_DISABLE_FIND_PACKAGE_OpenCASCADE=ON` builds without it). Without it the 3D view and the export work the same, with every device as a box. The view itself needs no OpenGL.

"Heat balance of the enclosure" works out, for the enclosure of a mounting surface, the power loss of its devices (the information `power_loss_w` in watts, typed in the dialog or carried by the symbol of the layout or of the schematic), its effective surface from its size and how it stands (the surface factors of IEC/TR 60890), the heat its walls give off (k · A · ΔT, with k from the surface resistances of EN ISO 6946 by default), the temperature inside without cooling, the cooling needed to keep the warmest inside temperature allowed (with the air flow of a filter fan or the size of an air/air heat exchanger) and the heating needed to keep the coldest. The conditions are kept with the mounting surface. It is a guide value for planning, not the verification of the temperature rise of IEC 61439-1.



### Story

The QElectroTech project was founded in 2007 by two french students, Xavier and Benoit.
Xavier developed the base application itself and made all technical choices about the development.
The first version of QET (0.1) was released on 09.03.2008.
However, both Xavier and Benoit do not participate anymore in the project since 2013.

Following this period, new developers and contributors took over the project and kept it alive.
The development and the many translations are actively maintained.
New functionalities and evolutions are planned to make QET ever better.

Nowadays, QET is not only used by many individuals, teachers and students but also by professional electricians and companies all over the world.

  
### Donate Money

If you love QElectroTech, you can help developers to buy new hardware to test
and implement new features. Thanks in advance for your generous donations.

For more information, look at [Paypal](https://www.paypal.com/donate/?cmd=_s-xclick&hosted_button_id=ZZHC9D7C3MDPC&ssrt=1694606609672)



