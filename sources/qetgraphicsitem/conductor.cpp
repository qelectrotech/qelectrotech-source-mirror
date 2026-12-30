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
#include <qetgraphicsitem/conductor.h>
#include <palettegraphicsview.h>
#include <shownkinds.h>
#include <lastusedstyle.h>
#include <conductorcolorcodes.h>
#include <qetproject.h>
#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <autoNum/numerotationcontextcommands.h>
#include <conductorautonumerotation.h>
#include <conductorsegment.h>
#include <conductorsegmentprofile.h>
#include <diagram.h>
#include <dataBase/projectdatabase.h>
#include <diagramcommands.h>
#include <qetdiagrameditor.h>
#include <qetgraphicsitem/terminal.h>
#include <ui/conductorpropertiesdialog.h>
#include "conductortextitem.h"
#include "conductordefinitionmark.h"
#include "conductorendlabels.h"
#include "element.h"
#include "dynamicelementtextitem.h"
#include "../wireroute.h"
#include <QetGraphicsItemModeler/qetgraphicshandleritem.h>
#include <utils/qetutils.h>
#include <wirehops.h>
#include <bridge/bridgemanager.h>
#include <QSettings>
#include <QtMath>
#include <algorithm>

#include <QApplication>
#include <QMultiHash>
#include <QtDebug>

namespace {
		//Bumped whenever a conductor changes shape, moves, or enters or
		//leaves a folio: the hops of every conductor may then change.
		//0 is never current, so a fresh cache is always rebuilt.
	quint64 s_conductor_geometry_generation = 1;
	void conductorGeometryChanged() { ++s_conductor_geometry_generation; }

		//The conductors of the last folio whose hops were computed, as
		//scene points and plain path bounds. Rebuilt only when the folio
		//or the generation changes, so a repaint (pan, zoom, selection)
		//costs no scene query: asking the scene for the conductors in a
		//rect strokes each one's shape, and on a folio of a few hundred
		//conductors that made every repaint 0.6 s slower.
	struct HopCandidate {
		const Conductor *conductor;
		QRectF rect;
		QVector<QPointF> points;
	};
	const Diagram *s_hop_candidates_diagram = nullptr;
	quint64 s_hop_candidates_generation = 0;
	QVector<HopCandidate> s_hop_candidates;

		/// Whether someone shaped the wire, for its symbols standing as
		/// they do now or another way: undoing their move brings it back
	bool hasShape(const ConductorProfilesGroup &profiles)
	{
		return std::any_of(profiles.cbegin(), profiles.cend(),
						   [](const ConductorProfile &profile) {
			return !profile.isNull();
		});
	}
}

#define PR(x) qDebug() << #x " = " << x;

bool Conductor::pen_and_brush_initialized = false;
QPen Conductor::conductor_pen = QPen();
QBrush Conductor::conductor_brush = QBrush();


class ConductorXmlRetroCompatibility
{
		friend class Conductor;

		static void loadSequential(const QDomElement &dom_element, const QString& seq, QStringList* list)
		{
			int i = 0;
			while (!dom_element.attribute(seq + QString::number(i+1)).isEmpty())
			{
					list->append(dom_element.attribute(seq + QString::number(i+1)));
					i++;
			}
		}

		static void loadSequential(const QDomElement &dom_element, Conductor *conductor)
		{
			autonum::sequentialNumbers sn;

			loadSequential(dom_element,"sequ_",&sn.unit);
			loadSequential(dom_element,"sequf_",&sn.unit_folio);
			loadSequential(dom_element,"seqt_",&sn.ten);
			loadSequential(dom_element,"seqtf_",&sn.ten_folio);
			loadSequential(dom_element,"seqh_",&sn.hundred);
			loadSequential(dom_element,"seqhf_",&sn.hundred_folio);

			conductor->replaceSequenceNum(sn);
		}
};

/**
	@brief Conductor::Conductor
	Default constructor.
	@param p1 : first terminal of this conductor.
	@param p2 : second terminal of this conductor.
*/
Conductor::Conductor(Terminal *p1, Terminal* p2) :
	terminal1(p1),
	terminal2(p2),
	m_mouse_over(false),
	m_text_item(nullptr),
	segments(nullptr),
	m_moving_segment(false),
	modified_path(false),
	has_to_save_profile(false),
	must_highlight_(Conductor::None)
{
	m_terminal1_alive = p1;
	m_terminal2_alive = p2;
		//set Zvalue at 11 to be upper than the DiagramImageItem and element
	setZValue(11);
	m_previous_z_value = zValue();
	m_uuid = QUuid::createUuid();
	static quint64 created = 0;
	m_creation_rank = ++created;

		//Add this conductor to the list of conductors of each of the two terminals
	bool ajout_p1 = terminal1 -> addConductor(this);
	bool ajout_p2 = terminal2 -> addConductor(this);
		//m_valid become false if the conductor can't be added to terminal (conductor already exist)
	m_valid = (!ajout_p1 || !ajout_p2) ? false : true;

		//Default attribute to paint a conductor
	if (!pen_and_brush_initialized)
	{
		conductor_pen.setJoinStyle(Qt::MiterJoin);
		conductor_pen.setCapStyle(Qt::SquareCap);
		conductor_pen.setColor(Qt::black);
		conductor_pen.setStyle(Qt::SolidLine);
		conductor_pen.setWidthF(1.0);
		conductor_brush.setColor(Qt::white);
		conductor_brush.setStyle(Qt::NoBrush);
		pen_and_brush_initialized = true;
	}

		//By default, the 4 profiles are nuls -> we must use priv_calculeConductor
	conductor_profiles.insert(Qt::TopLeftCorner,     ConductorProfile());
	conductor_profiles.insert(Qt::TopRightCorner,    ConductorProfile());
	conductor_profiles.insert(Qt::BottomLeftCorner,  ConductorProfile());
	conductor_profiles.insert(Qt::BottomRightCorner, ConductorProfile());

		//Generate the path of this conductor.
	generateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
	setFlags(QGraphicsItem::ItemIsSelectable | QGraphicsItem::ItemSendsScenePositionChanges);
	setAcceptHoverEvents(true);

		// Add the text field
	m_text_item = new ConductorTextItem(m_properties.text, this);
	connect(m_text_item, &ConductorTextItem::textEdited, this, &Conductor::displayedTextChanged);

		//The medium of its terminals: a conductor between two nozzles is a
		//pipe. Between two media, the medium of the terminal it starts from
		//(the one it was drawn from). Kept by setProperties() below.
	m_properties.m_medium = p1->medium();

		//Set the default conductor properties. The color, specifically, is
		//overridden by the last one applied via the F2 color editor this
		//session (#879), the same way LastUsedStyle already does for shapes.
	Diagram *dia = p1->diagram() ? p1->diagram() : p2->diagram();
	if (dia)
	{
		ConductorProperties properties = ConductorProperties::defaultsFor(
					medium(), dia->defaultConductorProperties);
			//The colour chosen for the next wires is not for a pipe
		if (medium() == TerminalData::Electrical) {
			if (LastUsedStyle::hasConductorColor())
				properties.color = LastUsedStyle::conductorColor();
				//A colour code from the toolbar also gives the colour text
				//and, for green-yellow, the stripes
			if (const auto *code = ConductorColorCodes::find(LastUsedStyle::conductorColorCode()))
				ConductorColorCodes::apply(*code, properties);
		}
		setProperties(properties);
	}
}

/**
	@brief Conductor::~Conductor
	Destructor. The conductor is removed from its terminal
*/
Conductor::~Conductor()
{
	conductorGeometryChanged();
	removeHandler();
		//An undone step that is dropped deletes its symbols before the
		//wires it added to them: their terminals may be gone already
	if (m_terminal1_alive) terminal1->removeConductor(this);
	if (m_terminal2_alive) terminal2->removeConductor(this);
	deleteSegments();
}

/**
	@brief Conductor::isValid
	@return true if conductor is valid else false;
	A non valid conductor, is a conductor without two terminal
*/
bool Conductor::isValid() const
{
	return m_valid;
}

/**
	Met a jour la representation graphique du conducteur en recalculant son
	trace. Cette fonction est typiquement appelee lorsqu'une seule des bornes du
	conducteur a change de position.
	@param rect Rectangle a mettre a jour
	@see QGraphicsPathItem::update()
*/
void Conductor::updatePath(const QRectF &rect) {
	QPointF p1, p2;
	p1 = terminal1 -> dockConductor();
	p2 = terminal2 -> dockConductor();
	if (keepsRoute()) {
		if (const ConductorProfile *route = segmentsCount() ? keptRoute() : nullptr)
			followRoute(*route);
		else
			generateConductorPath(p1, terminal1 -> orientation(), p2, terminal2 -> orientation());
	} else if (segmentsCount() && !conductor_profiles[currentPathType()].isNull())
		updateConductorPath(p1, terminal1 -> orientation(), p2, terminal2 -> orientation());
	else
		generateConductorPath(p1, terminal1 -> orientation(), p2, terminal2 -> orientation());
	calculateTextItemPosition();
	QGraphicsObject::update(rect);
}

/**
	@brief Conductor::routeAgain
	Route this wire again, as when the way the project routes its wires
	changes: a path saved with the project was routed the former way and is
	forgotten. A wire reshaped by hand is left as it is.
*/
void Conductor::routeAgain()
{
		//As updatePath() routes it: a shape for its symbols standing another
		//way does not count, except in a project whose wires keep their route
	if (modified_path
			&& (keepsRoute() || !conductor_profiles[currentPathType()].isNull()))
		return;
	forgetRoutedPath();
	updatePath();
}

/**
	@brief Conductor::keepsRoute
	@return true in a project whose wires keep their route when a symbol
	moves (QETProject::keepsWireRoutes())
*/
bool Conductor::keepsRoute() const
{
	const QETProject *project = diagram() ? diagram()->project() : nullptr;
	return project && project->keepsWireRoutes();
}

/**
	@brief Conductor::keptRoute
	@return the shape this wire follows when it keeps its route: the last
	one given to it. Null for a wire routed automatically at present.
*/
const ConductorProfile *Conductor::keptRoute() const
{
	const ConductorProfile *last = nullptr;
	if (!modified_path) return last;
	for (auto it = conductor_profiles.cbegin() ; it != conductor_profiles.cend() ; ++it)
		if (!it->isNull() && (!last || it->number > last->number)) last = &it.value();
	return last;
}

/**
	@brief Conductor::followRoute
	Draw this wire along @p route, changed next to the ends that moved since
	(WireRoute::followEnds()), or route it anew if that cannot be done
*/
void Conductor::followRoute(const ConductorProfile &route)
{
	const QPointF p1 = terminal1 -> dockConductor();
	const QPointF p2 = terminal2 -> dockConductor();
	QList<QPointF> points = WireRoute::followEnds(
				route.route, route.beginOrientation, route.endOrientation,
				p1 - route.begin, p2 - route.end);
		//A symbol turned or mirrored since: not straight through it
	QList<QPointF> back = points;
	std::reverse(back.begin(), back.end());
	const bool through = !points.isEmpty() &&
			((terminal1 -> orientation() != route.beginOrientation
			 && WireRoute::leavesBackwards(points, terminal1 -> orientation()))
			|| (terminal2 -> orientation() != route.endOrientation
				&& WireRoute::leavesBackwards(back, terminal2 -> orientation())));
	if (points.isEmpty() || through) {
		generateConductorPath(p1, terminal1 -> orientation(), p2, terminal2 -> orientation());
		return;
	}
	points = WireRoute::withEndLines(points);
	for (QPointF &point : points) point = mapFromScene(point);
	pointsToSegments(points);
	segmentsToPath();
}

/**
	@brief Conductor::translateRoute
	Both symbols of this wire were moved together by @p movement: the shape
	it was given goes along as a whole
*/
void Conductor::translateRoute(const QPointF &movement)
{
	for (ConductorProfile &profile : conductor_profiles) profile.translate(movement);
}

/**
	@brief Conductor::takeRoute
	From now on a wire someone shaped follows its symbols from the shape it
	has at present: the project's way of following them changed. One routed
	automatically at present forgets the shapes it had before.
*/
void Conductor::takeRoute()
{
	if (modified_path) {
		saveProfile(false);
	} else {
		for (ConductorProfile &profile : conductor_profiles) profile.setNull();
	}
}

/**
	@brief Conductor::restoreProfiles
	Give this wire back the shapes it had before takeRoute(). It is drawn
	as it is: what they are for comes with the next move.
*/
void Conductor::restoreProfiles(const ConductorProfilesGroup &profiles)
{
	conductor_profiles = profiles;
}

/**
	@brief Conductor::applyKeptRoute
	Draw this wire by the shapes it has now, all of them known: along the
	one it keeps, or routed anew when none is left
*/
void Conductor::applyKeptRoute()
{
	modified_path = hasShape(conductor_profiles);
	if (const ConductorProfile *route = keptRoute())
		followRoute(*route);
	else
		generateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(),
							  terminal2 -> dockConductor(), terminal2 -> orientation());
	storePath();
	if (properties().type == ConductorProperties::Multi) {
		calculateTextItemPosition();
	}
}

/**
	@brief Conductor::segmentsToPath
	Generate the QPainterPath from the list of points
*/
void Conductor::segmentsToPath()
{
	QPainterPath path;

	if (segments == nullptr)
		setPath(path);

		//Start the path
	path.moveTo(segments -> firstPoint());
		//Each segments
	ConductorSegment *segment = segments;
	while(segment -> hasNextSegment()) {
		path.lineTo(segment -> secondPoint());
		segment = segment -> nextSegment();
	}
		//Finish the path
	path.lineTo(segment -> secondPoint());

	setPath(path);
	storePath();

		//If conductor is selected and he's not being modified
		//we update the position of the handlers
	if (isSelected() && !m_moving_segment)
	{
		if(handlerPoints().size() == m_handler_vector.size())
			adjustHandlerPos();
		else
		{
			removeHandler();
			addHandler();
		}
	}
}

/**
	Gere les updates
	@param p1 Coordonnees du point d'amarrage de la borne 1
	@param o1 Orientation de la borne 1
	@param p2 Coordonnees du point d'amarrage de la borne 2
	@param o2 Orientation de la borne 2
*/
void Conductor::updateConductorPath(const QPointF &p1, Qet::Orientation o1, const QPointF &p2, Qet::Orientation o2) {
	ConductorProfile &conductor_profile = conductor_profiles[currentPathType()];

	Q_ASSERT_X(conductor_profile.segmentsCount(QET::Both) > 1, "Conductor::priv_modifieConductor", "pas de points a modifier");
	Q_ASSERT_X(!conductor_profile.isNull(),                 "Conductor::priv_modifieConductor", "pas de profil utilisable");

	// recupere les coordonnees fournies des bornes
	// retrieve the coordinates provided for the terminals
	QPointF new_p1 = mapFromScene(p1);
	QPointF new_p2 = mapFromScene(p2);
	QRectF new_rect = QRectF(new_p1, new_p2);

	// recupere la largeur et la hauteur du profil
	// retrieve the width and height of the profile
	qreal profile_width  = conductor_profile.width();
	qreal profile_height = conductor_profile.height();

	// calcule les differences verticales et horizontales a appliquer
	// calculates the vertical and horizontal differences to be applied
	qreal h_diff = (qAbs(new_rect.width())  - qAbs(profile_width) ) * getSign(profile_width);
	qreal v_diff = (qAbs(new_rect.height()) - qAbs(profile_height)) * getSign(profile_height);

	// A profile with no segment of non-zero length along an axis has nowhere
	// to put a difference along that axis: it would be dropped and the last
	// point would join the terminal diagonally. Every straight conductor
	// loaded from a file is like this, as a zero-length segment is saved as
	// horizontal (bugtracker #105). Generate a new path instead, as when
	// there is no profile for this path type.
	const auto can_absorb = [](qreal diff, const QList<ConductorSegmentProfile *> &segments_list) {
		if (qAbs(diff) <= 0.01) return(true);
		for (ConductorSegmentProfile *csp : segments_list) {
			if (csp -> length) return(true);
		}
		return(false);
	};
	if (!can_absorb(h_diff, conductor_profile.horizontalSegments()) ||
		!can_absorb(v_diff, conductor_profile.verticalSegments())) {
		generateConductorPath(p1, o1, p2, o2);
		return;
	}

	// applique les differences aux segments
	// apply the differences to the segments
	QMultiHash<ConductorSegmentProfile *, qreal> segments_lengths;
	segments_lengths.unite(shareOffsetBetweenSegments(h_diff, conductor_profile.horizontalSegments()));
	segments_lengths.unite(shareOffsetBetweenSegments(v_diff, conductor_profile.verticalSegments()));

	// en deduit egalement les coefficients d'inversion (-1 pour une inversion, +1 pour conserver le meme sens)
	// also deduce the inversion coefficients (-1 for inversion, +1 to keep the same direction)
	int horiz_coeff = getCoeff(new_rect.width(),  profile_width);
	int verti_coeff = getCoeff(new_rect.height(), profile_height);

	// genere les nouveaux points
	// generate the new points
	QList<QPointF> points;
	points << new_p1;
	int limit = conductor_profile.segments.count() - 1;
	for (int i = 0 ; i < limit ; ++ i) {
		// dernier point
		// last point
		QPointF previous_point = points.last();

		// profil de segment de conducteur en cours
		// current conductor segment profile
		ConductorSegmentProfile *csp = conductor_profile.segments.at(i);

		// coefficient et offset a utiliser pour ce point
		// coefficient and offset to be used for this point
		qreal coeff = csp -> isHorizontal ? horiz_coeff : verti_coeff;
		qreal offset_applied = segments_lengths.value(csp);

		// applique l'offset et le coeff au point
		// apply coefficient and offset to point
		if (csp -> isHorizontal) {
			points << QPointF (
				previous_point.x() + (coeff * offset_applied),
				previous_point.y()
			);
		} else {
			points << QPointF (
				previous_point.x(),
				previous_point.y() + (coeff * offset_applied)
			);
		}
	}
	points << new_p2;
	pointsToSegments(points);
	segmentsToPath();
}

/**
	@param offset Longueur a repartir entre les segments
	@param segments_list Segments sur lesquels il faut repartir la longueur
	@param precision seuil en-deca duquel on considere qu'il ne reste rien a repartir
*/
QHash<ConductorSegmentProfile *, qreal> Conductor::shareOffsetBetweenSegments(
	const qreal &offset,
	const QList<ConductorSegmentProfile *> &segments_list,
	const qreal &precision
) const
{
	// construit le QHash qui sera retourne
	QHash<ConductorSegmentProfile *, qreal> segments_hash;
	foreach(ConductorSegmentProfile *csp, segments_list) {
		segments_hash.insert(csp, csp -> length);
	}

	// memorise le signe de la longueur de chaque segement
	QHash<ConductorSegmentProfile *, int> segments_signs;
	foreach(ConductorSegmentProfile *csp, segments_hash.keys()) {
		segments_signs.insert(csp, getSign(csp -> length));
	}

	//qDebug() << "repartition d'un offset de" << offset << "px sur" << segments_list.count() << "segments";

	// repartit l'offset sur les segments
	qreal remaining_offset = offset;
	while (remaining_offset > precision || remaining_offset < -precision) {
		// recupere le nombre de segments differents ayant une longueur non nulle
		uint segments_count = 0;
		foreach(ConductorSegmentProfile *csp, segments_hash.keys()) if (segments_hash[csp]) ++ segments_count;
		//qDebug() << "  remaining_offset =" << remaining_offset;
		qreal local_offset = remaining_offset / segments_count;
		//qDebug() << "  repartition d'un offset local de" << local_offset << "px sur" << segments_count << "segments";
		remaining_offset = 0.0;
		foreach(ConductorSegmentProfile *csp, segments_hash.keys()) {
			// ignore les segments de longueur nulle
			if (!segments_hash[csp]) continue;
			// applique l'offset au segment
			//qreal segment_old_length = segments_hash[csp];
			segments_hash[csp] += local_offset;

			// (la longueur du segment change de signe) <=> (le segment n'a pu absorbe tout l'offset)
			if (segments_signs[csp] != getSign(segments_hash[csp])) {

				// on remet le trop-plein dans la reserve d'offset
				remaining_offset += qAbs(segments_hash[csp]) * getSign(local_offset);
				//qDebug() << "    trop-plein de" << qAbs(segments_hash[csp]) * getSign(local_offset) << "remaining_offset =" << remaining_offset;
				segments_hash[csp] = 0.0;
			} else {
				//qDebug() << "    offset local de" << local_offset << "accepte";
			}
		}
	}

	return(segments_hash);
}

/**
	@brief Conductor::turnsAtTerminals
	@return true if the project lets a wire turn right at a terminal
	(QETProject::wiresTurnAtTerminals()). A wire is routed as soon as it is
	made, before it is on a folio: its terminals then tell the project.
*/
bool Conductor::turnsAtTerminals() const
{
	Diagram *dia = diagram();
	if (!dia) dia = terminal1 -> diagram();
	if (!dia) dia = terminal2 -> diagram();
	return dia && dia -> project() && dia -> project() -> wiresTurnAtTerminals();
}

namespace {
		/// Whether a wire that leaves a terminal by @p inward goes against
		/// the way the terminal faces: back through its symbol. Less than a
		/// pixel does not show.
	bool goesBackwards(const QPointF &inward, Qet::Orientation facing)
	{
		switch (facing) {
			case Qet::North: return inward.y() > 1;
			case Qet::East:  return inward.x() < -1;
			case Qet::South: return inward.y() < -1;
			case Qet::West:  return inward.x() > 1;
		}
		return false;
	}
}

/**
	Calcule un trajet "par defaut" pour le conducteur
	@param p1 Coordonnees du point d'amarrage de la borne 1
	@param o1 Orientation de la borne 1
	@param p2 Coordonnees du point d'amarrage de la borne 2
	@param o2 Orientation de la borne 2
	@param go_round true to run straight out of each terminal even if the
	project lets wires turn right there
*/
void Conductor::generateConductorPath(const QPointF &p1, Qet::Orientation o1, const QPointF &p2, Qet::Orientation o2, bool go_round) {
	if (useRoutedPath(p1, o1, p2, o2)) return;
	m_routed_path = false;
	QPointF sp1, sp2, depart, newp1, newp2, arrivee, depart0, arrivee0;
	Qet::Orientation ori_depart, ori_arrivee;

	// s'assure qu'il n'y a ni points
	QList<QPointF> points;

	// mappe les points par rapport a la scene
	sp1 = mapFromScene(p1);
	sp2 = mapFromScene(p2);

	// prolonge les bornes
	// extend the terminals, unless the project lets wires turn right there
	const bool turns_at_terminals = !go_round && turnsAtTerminals();
	newp1 = turns_at_terminals ? sp1 : extendTerminal(sp1, o1);
	newp2 = turns_at_terminals ? sp2 : extendTerminal(sp2, o2);

	const bool vertical = o1 == Qet::North || o1 == Qet::South;
	const bool aligned = vertical ? sp1.x() == sp2.x() : sp1.y() == sp2.y();
	if (aligned && Qet::isOpposed(o1, o2)) {
		const int direction = o1 == Qet::North || o1 == Qet::West ? -1 : 1;
		const auto alongWire = [vertical, direction](const QPointF &point) {
			return direction * (vertical ? point.y() : point.x());
		};
		const bool stubsCross = alongWire(newp1) > alongWire(newp2);
		const qreal dockGap = alongWire(sp2) - alongWire(sp1);
		const Element *firstElement = terminal1->parentElement();
		const Element *secondElement = terminal2->parentElement();
		const bool docksOverlapBetweenSymbols = dockGap < 0 &&
			firstElement && secondElement &&
			alongWire(firstElement->scenePos()) <= alongWire(p2) &&
			alongWire(p1) <= alongWire(secondElement->scenePos());
		if (stubsCross && (dockGap > 0 || docksOverlapBetweenSymbols)) {
			// Keep a middle segment for the wire's editing handle.
			const QPointF stub = (sp2 - sp1) / 3;
			pointsToSegments({sp1, sp1 + stub, sp2 - stub, sp2});
			segmentsToPath();
			return;
		}
	}

	// distingue le depart de l'arrivee : le trajet se fait toujours de gauche a droite (apres prolongation)
	if (newp1.x() <= newp2.x()) {
		depart      = newp1;
		arrivee     = newp2;
		depart0     = sp1;
		arrivee0    = sp2;
		ori_depart  = o1;
		ori_arrivee = o2;
	} else {
		depart      = newp2;
		arrivee     = newp1;
		depart0     = sp2;
		arrivee0    = sp1;
		ori_depart  = o2;
		ori_arrivee = o1;
	}

	// debut du trajet
	points << depart0;

	// prolongement de la borne de depart
	// extend start terminal
	points << depart;

	// commence le vrai trajet
	// starts the real path
	//
	// Each cas "3"/"4" below inserts a two-point bridge along one axis, at a
	// coordinate on the OTHER axis computed as a midpoint and then snapped
	// to the grid by a loop that walks it strictly downward until it
	// divides evenly. Whenever depart and arrivee already agree on the axis
	// the bridge would run along, that bridge is unneeded -- the midpoint
	// starts on the correct value already, but the snap can still walk it
	// off, or, if it happens to already be on-grid, the two bridge points
	// just duplicate depart and arrivee outright. Either way the result is
	// a short out-and-back excursion, or a longer looping detour, at a join
	// that needed no bridge in the first place (bugtracker #734). Skip the
	// bridge in exactly that case; depart and arrivee already form the
	// direct run. Which axis each cas guards on is noted at each site below
	// -- descendant and montant are not mirror images of each other here.
	if (depart.y() < arrivee.y()) {
		// trajet descendant
		if ((ori_depart == Qet::North && (ori_arrivee == Qet::South || ori_arrivee == Qet::West)) || (ori_depart == Qet::East && ori_arrivee == Qet::West)) {
			// cas "3": bridge is vertical, at a shared x between depart.y()
			// and arrivee.y() -- unnecessary exactly when depart and
			// arrivee already share an x. Compared qRound()ed, the same
			// rounding the bridge coordinate itself is computed with below:
			// an exact != would miss a pair that's already grid-equal after
			// rounding but off by a sub-pixel remainder, and still route a
			// degenerate bridge for it.
			if (qRound(depart.x()) != qRound(arrivee.x())) {
				int ligne_inter_x = qRound(depart.x() + arrivee.x()) / 2;
				while (ligne_inter_x % Diagram::xGrid) -- ligne_inter_x;
				points << QPointF(ligne_inter_x, depart.y());
				points << QPointF(ligne_inter_x, arrivee.y());
			}
		} else if ((ori_depart == Qet::South && (ori_arrivee == Qet::North || ori_arrivee == Qet::East)) || (ori_depart == Qet::West && ori_arrivee == Qet::East)) {
			// cas "4": bridge is horizontal, at a shared y between
			// depart.x() and arrivee.x() -- unnecessary exactly when depart
			// and arrivee already share a y. (Always true in this branch,
			// since "descendant" requires depart.y() < arrivee.y() strictly
			// -- kept for symmetry with the "montant" branch below.)
			if (qRound(depart.y()) != qRound(arrivee.y())) {
				int ligne_inter_y = qRound(depart.y() + arrivee.y()) / 2;
				while (ligne_inter_y % Diagram::yGrid) -- ligne_inter_y;
				points << QPointF(depart.x(), ligne_inter_y);
				points << QPointF(arrivee.x(), ligne_inter_y);
			}
		} else if ((ori_depart == Qet::North || ori_depart == Qet::East) && (ori_arrivee == Qet::North || ori_arrivee == Qet::East)) {
			points << QPointF(arrivee.x(), depart.y()); // cas "2"
		} else {
			points << QPointF(depart.x(), arrivee.y()); // cas "1"
		}
	} else {
		// trajet montant
		if ((ori_depart == Qet::West && (ori_arrivee == Qet::East || ori_arrivee == Qet::South)) || (ori_depart == Qet::North && ori_arrivee == Qet::South)) {
			// cas "3": bridge is horizontal, at a shared y between
			// depart.x() and arrivee.x() -- unnecessary exactly when depart
			// and arrivee already share a y (the West->East case
			// diagnosed for #734: two stubs extended onto the same y run
			// straight into each other, no bridge needed). Compared
			// qRound()ed, same as the other three guards.
			if (qRound(depart.y()) != qRound(arrivee.y())) {
				int ligne_inter_y = qRound(depart.y() + arrivee.y()) / 2;
				while (ligne_inter_y % Diagram::yGrid) -- ligne_inter_y;
				points << QPointF(depart.x(), ligne_inter_y);
				points << QPointF(arrivee.x(), ligne_inter_y);
			}
		} else if ((ori_depart == Qet::East && (ori_arrivee == Qet::West || ori_arrivee == Qet::North)) || (ori_depart == Qet::South && ori_arrivee == Qet::North)) {
			// cas "4": bridge is vertical, at a shared x between depart.y()
			// and arrivee.y() -- unnecessary exactly when depart and
			// arrivee already share an x.
			if (qRound(depart.x()) != qRound(arrivee.x())) {
				int ligne_inter_x = qRound(depart.x() + arrivee.x()) / 2;
				while (ligne_inter_x % Diagram::xGrid) -- ligne_inter_x;
				points << QPointF(ligne_inter_x, depart.y());
				points << QPointF(ligne_inter_x, arrivee.y());
			}
		} else if ((ori_depart == Qet::West || ori_depart == Qet::North) && (ori_arrivee == Qet::West || ori_arrivee == Qet::North)) {
			points << QPointF(depart.x(), arrivee.y()); // cas "2"
		} else {
			points << QPointF(arrivee.x(), depart.y()); // cas "1"
		}
	}

	// fin du vrai trajet
	points << arrivee;

	// prolongement de la borne d'arrivee
	points << arrivee0;

	// inverse eventuellement l'ordre des points afin que le trajet soit exprime de la borne 1 vers la borne 2
	if (newp1.x() > newp2.x()) {
		QList<QPointF> points2;
		for (int i = points.size() - 1 ; i >= 0 ; -- i) points2 << points.at(i);
		points = points2;
	}

	if (turns_at_terminals) {
		// The first and last segments, which a drag holds fixed, have no
		// length here. Keep only the corners between them: a point in line
		// with the ones beside it would give an editing handle that moves
		// nothing, or two handles on the same straight run.
		for (int i = points.size() - 3 ; i > 1 ; -- i) {
			const QPointF before = points.at(i - 1);
			const QPointF at     = points.at(i);
			const QPointF after  = points.at(i + 1);
			if ((before.x() == at.x() && at.x() == after.x()) ||
				(before.y() == at.y() && at.y() == after.y()))
				points.removeAt(i);
		}
		// No bridge was made for two terminals less than a pixel out of
		// line: a corner keeps every segment horizontal or vertical.
		if (points.size() == 4 &&
			points.at(1).x() != points.at(2).x() &&
			points.at(1).y() != points.at(2).y())
			points.insert(2, QPointF(points.at(2).x(), points.at(1).y()));

		// A wire that would go back through the symbol of one of its
		// terminals runs straight out of them first, to go round it.
		QPointF end, inward;
		if ((ConductorEndLabels::endOf(points, true, &end, &inward) &&
			 goesBackwards(inward, o1)) ||
			(ConductorEndLabels::endOf(points, false, &end, &inward) &&
			 goesBackwards(inward, o2))) {
			generateConductorPath(p1, o1, p2, o2, true);
			return;
		}
	}

	pointsToSegments(points);
	segmentsToPath();
}

/**
 * @brief Conductor::extendTerminal
 * @param terminal : point to extend (must be the docking point of a terminal)
 * @param terminal_orientation : the orientation of the terminal
 * @param ext_size : how many to extrend (10 by default)
 * @return the point with an extension of @ext_size
 * and rounded to nearest multiple of ten
 * in order to be snapped to the grid of the diagram.
 */
QPointF Conductor::extendTerminal(const QPointF &terminal, Qet::Orientation terminal_orientation, qreal ext_size)
{
	QPointF extended_terminal;
	switch(terminal_orientation) {
		case Qet::North:
			extended_terminal = QPointF(terminal.x(),
										std::round((terminal.y() - ext_size)/10)*10);
			break;
		case Qet::East:
			extended_terminal = QPointF(std::round((terminal.x() + ext_size)/10)*10,
										terminal.y());
			break;
		case Qet::South:
			extended_terminal = QPointF(terminal.x(),
										std::round((terminal.y() + ext_size)/10)*10);
			break;
		case Qet::West:
			extended_terminal = QPointF(std::round((terminal.x() - ext_size)/10)*10,
										terminal.y());
			break;
		default: extended_terminal = terminal;
	}

	return(extended_terminal);
}

namespace {
	/// See Conductor::outlinesLightWires(); -1 until read from the settings
	int s_outlines_light_wires = -1;
	/// See Conductor::drawsCoreColors(); -1 until read from the settings
	int s_draws_core_colors = -1;
	/// A two-colour core with no stripe length of its own gets this one,
	/// the one a green-yellow wire picked from the colour menu gets
	constexpr qreal core_dash_size = 10;

	/**
		@return the colour code of the cable core @p properties is, when
		Conductor::drawsCoreColors() and the core's colour is a known one;
		nullptr otherwise
	*/
	const ConductorColorCodes::Code *drawnCoreColor(const ConductorProperties &properties)
	{
		if (!Conductor::drawsCoreColors()) return nullptr;
		return ConductorColorCodes::findCoreColor(
			ConductorColorCodes::coreColor(properties));
	}
	/// A wire lighter than this (0 black, 1 white) gets the outline
	constexpr qreal light_wire_lightness = 0.85;
}

/**
	@brief Conductor::outlinesLightWires
	@return true if a white or very pale wire is drawn with a thin black
	outline, so it shows on a white folio. Off by default.
*/
bool Conductor::outlinesLightWires()
{
	if (s_outlines_light_wires < 0) {
		QSettings settings;
		s_outlines_light_wires = settings.value(
			QStringLiteral("diagrameditor/outline_light_wires"), false).toBool();
	}
	return s_outlines_light_wires;
}

/**
	@brief Conductor::setOutlinesLightWires
	@param outline : see outlinesLightWires(); kept in the settings
*/
void Conductor::setOutlinesLightWires(bool outline)
{
	s_outlines_light_wires = outline;
	QSettings settings;
	settings.setValue(QStringLiteral("diagrameditor/outline_light_wires"), outline);
}

/**
	@brief Conductor::drawsCoreColors
	@return true if a wire which is a core of a cable is drawn in the
	colour its cable gives that core (BK, GNYE, or "sw", "gnge" of DIN
	47100), in place of its own colour. Off by default. Nothing is
	stored: the wire keeps its own colour, used again once it is no
	core any more or the setting is off.
*/
bool Conductor::drawsCoreColors()
{
	if (s_draws_core_colors < 0) {
		QSettings settings;
		s_draws_core_colors = settings.value(
			QStringLiteral("diagrameditor/draw_core_colors"), false).toBool();
	}
	return s_draws_core_colors;
}

/**
	@brief Conductor::setDrawsCoreColors
	@param draw : see drawsCoreColors(); kept in the settings
*/
void Conductor::setDrawsCoreColors(bool draw)
{
	s_draws_core_colors = draw;
	QSettings settings;
	settings.setValue(QStringLiteral("diagrameditor/draw_core_colors"), draw);
}

/**
	Dessine le conducteur sans antialiasing.
	@param painter Le QPainter a utiliser pour dessiner le conducteur
	@param options Les options de style pour le conducteur
	@param qw Le QWidget sur lequel on dessine
*/
void Conductor::paint(QPainter *painter, const QStyleOptionGraphicsItem *options, QWidget *qw)
{
		//Nothing to draw between two terminals on the same point: the
		//path would be the two terminals' stubs, drawn over their symbols
	if (endsTouch())
		return;
	painter -> save();
	painter -> setRenderHint(QPainter::Antialiasing, false);

		// Set the color of conductor
		//In the dark mode a red pick and a blue highlight would look like
		//the red and light blue conductors around them
	const QET::Palette::SheetInk sheet_ink = PaletteGraphicsView::paintingInk(qw);
	PotentialType potential_type;
	const bool typed = potentialTypeFormat(&potential_type);
		//A core of a cable takes the colour of its core, when asked for;
		//a potential type, which the project draws from, still wins
	const ConductorColorCodes::Code *core = typed ? nullptr : drawnCoreColor(m_properties);
	QColor final_conductor_color(typed ? potential_type.color
								 : core ? core->color : m_properties.color);
		//False when a highlight, alert or selection colour replaces it
	bool own_colour = false;
	if (m_preview) {
		final_conductor_color = QColor(160, 160, 160);
	} else if (must_highlight_ == Normal) {
		final_conductor_color = QET::Palette::highlightColor(sheet_ink);
	} else if (must_highlight_ == Alert) {
		final_conductor_color =QColor::fromRgb(255, 69, 0, 255);
	} else if (isSelected()) {
		final_conductor_color = QET::Palette::pickedColor(sheet_ink);
	} else {
		own_colour = true;
		if (Diagram *parent_diagram = diagram()) {
			if (!parent_diagram -> drawColoredConductors()) {
				final_conductor_color = Qt::black;
			}
		}
	}

		//Draw the conductor bigger when is hovered
		//drawnWidth() is this, for the check of line widths
	const qreal cond_size = typed ? potential_type.width : m_properties.cond_size;
	conductor_pen.setWidthF(m_mouse_over? cond_size +4 : cond_size);

		//Set the QPen and QBrush to the QPainter
	painter -> setBrush(conductor_brush);
	QPen final_conductor_pen = conductor_pen;

		//Set the conductor style. Qt's own dashes (4 on, 2 off) leave
		//gaps too short to tell a dashed or a dash-dotted conductor from
		//a solid one at a normal zoom, so these two get longer gaps
	final_conductor_pen.setColor(final_conductor_color);
	const Qt::PenStyle cond_style = typed ? potential_type.style : m_properties.style;
		//The type says how the line looks, so the conductor's own pattern
		//stays stored but is not applied
	const bool custom_pattern = !typed && m_properties.m_dash_pattern.apply(
				final_conductor_pen, m_properties.style);
	if (!custom_pattern)
	{
		if (cond_style == Qt::DashLine)
			final_conductor_pen.setDashPattern({5, 4});
		else if (cond_style == Qt::DashDotLine)
			final_conductor_pen.setDashPattern({6, 4, 1, 4});
		else
			final_conductor_pen.setStyle(cond_style);
	}
	final_conductor_pen.setJoinStyle(Qt::SvgMiterJoin); // better rendering with dot

		//Use a cosmetic line, below a certain zoom. A custom pattern is
		//in drawing units, which a cosmetic pen cannot follow
	if (!custom_pattern && options && options->levelOfDetailFromTransform(painter->worldTransform()) < 0.5)
	{
		final_conductor_pen.setCosmetic(true);
	}

	painter -> setPen(final_conductor_pen);

		//Draw the conductor, with a hop at each crossing if the project asks for them
	const QPainterPath painted_path = paintedPath();
		//A white wire is invisible on a white folio: draw a black line,
		//one unit wider on each side, under it. Only for the wire's own
		//colour, not a highlight or selection colour
	const bool outlined = outlinesLightWires() && own_colour
			&& final_conductor_color.lightnessF() > light_wire_lightness;
	if (outlined)
	{
		QPen outline_pen = final_conductor_pen;
		outline_pen.setColor(Qt::black);
		const qreal wire_width = final_conductor_pen.widthF();
		outline_pen.setWidthF(wire_width + 2);
			//A dash pattern is in pen widths: keep the dashes where the
			//wire's own are, so a dashed wire stays dashed
		if (outline_pen.style() != Qt::SolidLine && wire_width > 0)
		{
			QVector<qreal> pattern = final_conductor_pen.dashPattern();
			for (qreal &length : pattern)
				length *= wire_width / (wire_width + 2);
			outline_pen.setDashPattern(pattern);
		}
		painter->save();
		painter->setPen(outline_pen);
		painter->drawPath(painted_path);
		painter->restore();
		painter->setPen(final_conductor_pen);
	}
	painter -> drawPath(painted_path);
		//Draw the second color
	const bool bicolor = core ? core->isTwoColour() : m_properties.m_bicolor;
	if (bicolor && !typed)
	{
		final_conductor_pen.setColor(core ? core->color_2 : m_properties.m_color_2);
		final_conductor_pen.setStyle(Qt::CustomDashLine);
		const qreal dash_size = core && m_properties.m_dash_size < 2
				? core_dash_size : m_properties.m_dash_size;
		QVector<qreal> dash_pattern;
		dash_pattern << dash_size << dash_size *2;
		final_conductor_pen.setDashPattern(dash_pattern);
		painter->save();
		painter->setPen(final_conductor_pen);
		painter->drawPath(painted_path);
		painter->restore();
	}

	if (m_properties.type == ConductorProperties::Single) {
		painter -> setBrush(final_conductor_color);
		m_properties.singleLineProperties.draw(
			painter,
			middleSegment() -> isHorizontal() ? QET::Horizontal : QET::Vertical,
			QRectF(middleSegment() -> middle() - QPointF(12.0, 12.0), QSizeF(24.0, 24.0))
		);
		if (isSelected()) painter -> setBrush(Qt::NoBrush);
	}

		//Draw the junctions
	QList<QPointF> junctions_list = junctions();
	if (!junctions_list.isEmpty()) {
		final_conductor_pen.setStyle(Qt::SolidLine);
		if (outlined) final_conductor_pen.setColor(Qt::black);
		QBrush junction_brush(final_conductor_color, Qt::SolidPattern);
		painter -> setPen(final_conductor_pen);
		painter -> setBrush(junction_brush);
		painter -> setRenderHint(QPainter::Antialiasing, true);
			// The junction dot has to read as a dot on top of the conductor
			// that carries it, so it scales with the conductor width instead
			// of being a fixed 3.0 across: on a wide conductor a 3.0 dot is
			// narrower than the line and simply disappears (bugtracker #108).
			//
			// Floored at the historic 3.0 so nothing changes for the default
			// width of 1.0 or anything thinner -- only the wide conductors
			// the report is about are affected. m_properties.cond_size is
			// used rather than the pen, whose width is inflated by 4 while
			// the mouse is over the conductor.
		const qreal junction_diameter = qMax(3.0, 3.0 * cond_size);
		const qreal junction_radius = junction_diameter / 2.0;
		foreach(QPointF point, junctions_list) {
			painter -> drawEllipse(QRectF(point.x() - junction_radius,
						      point.y() - junction_radius,
						      junction_diameter,
						      junction_diameter));
		}
	}

	painter -> restore();
}

/// @return le Diagram auquel ce conducteur appartient, ou 0 si ce conducteur est independant
Diagram *Conductor::diagram() const
{
	return(qobject_cast<Diagram *>(scene()));
}

/**4
	@return le champ de texte associe a ce conducteur
*/
ConductorTextItem *Conductor::textItem() const
{
	return(m_text_item);
}

/**
	Methode de validation d'element XML
	@param e Un element XML sense represente un Conducteur
	@return true si l'element XML represente bien un Conducteur ; false sinon
*/
bool Conductor::valideXml(QDomElement &e){
	// verifie le nom du tag
	if (e.tagName() != "conductor") return(false);

	// verifie la presence des attributs minimaux
	if (!e.hasAttribute("terminal1")) return(false);
	if (!e.hasAttribute("terminal2")) return(false);

	bool conv_ok;
	// parse l'abscisse
	if (e.hasAttribute("element1")) {
		if (QUuid(e.attribute("element1")).isNull())
			return false;
		if (QUuid(e.attribute("terminal1")).isNull())
			return false;
	} else {
		e.attribute("terminal1").toInt(&conv_ok);
		if (!conv_ok) return(false);
	}

	// parse l'ordonnee
	if (e.hasAttribute("element2")) {
		if (QUuid(e.attribute("element2")).isNull())
			return false;
		if (QUuid(e.attribute("terminal2")).isNull())
			return false;
	} else {
		e.attribute("terminal2").toInt(&conv_ok);
		if (!conv_ok) return(false);
	}
	return(true);
}

/**
	@brief Conductor::mouseDoubleClickEvent
	Manage the mouse double click
	@param event
*/
void Conductor::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) {
	event->accept();
	editProperty();
}

/**
	@brief Conductor::mousePressEvent
	Manage the mouse press event
	@param event
*/
void Conductor::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	QGraphicsObject::mousePressEvent(event);
	m_last_press.start();
	m_last_press_pos = event->scenePos();

	if (event->modifiers() & Qt::ControlModifier)
		setSelected(!isSelected());
}

/**
	@brief Conductor::mouseReleaseEvent
	@param event
*/
void Conductor::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
	if (!(event -> modifiers() & Qt::ControlModifier))
		QGraphicsObject::mouseReleaseEvent(event);
}

/**
	@brief Conductor::hoverEnterEvent
	Manage the hover enter event
	@param event
*/
void Conductor::hoverEnterEvent(QGraphicsSceneHoverEvent *event) {
	Q_UNUSED(event);
	m_mouse_over = true;
	update();
}

/**
	@brief Conductor::hoverLeaveEvent
	Manage the mouse leave event
	@param event
*/
void Conductor::hoverLeaveEvent(QGraphicsSceneHoverEvent *event) {
	Q_UNUSED(event);
	update();
	m_mouse_over = false;
}

/**
	@brief Conductor::itemChange
	@param change
	@param value
	@return
*/
QVariant Conductor::itemChange(GraphicsItemChange change, const QVariant &value)
{
	if (change == QGraphicsItem::ItemSelectedChange)
	{
		if (value.toBool())
		{
			m_previous_z_value = zValue();
			setZValue(qAbs(m_previous_z_value) + 10000);
			addHandler();
		}
		else
		{
			setZValue(m_previous_z_value);
			removeHandler();
		}
	}
	else if (change == QGraphicsItem::ItemSceneHasChanged)
	{
		if (m_profiles_waiting && diagram()) {
			m_profiles_waiting = false;
			if (keepsRoute()) applyKeptRoute();
		}
		conductorGeometryChanged();
		calculateTextItemPosition();

		if(!scene())
			removeHandler();
		else if (scene() && isSelected())
			addHandler();
	}
	else if (change == QGraphicsItem::ItemVisibleHasChanged) {
		calculateTextItemPosition();
	}
	else if (change == QGraphicsItem::ItemPositionHasChanged && isSelected()) {
		adjustHandlerPos();
	}
	else if (change == QGraphicsItem::ItemScenePositionHasChanged) {
		storeLayout();
		conductorGeometryChanged();
	}

	return(QGraphicsObject::itemChange(change, value));
}

/**
	@brief Conductor::sceneEventFilter
	@param watched
	@param event
	@return
*/
bool Conductor::sceneEventFilter(QGraphicsItem *watched, QEvent *event)
{
		//Watched must be an handler
	if(watched->type() == QetGraphicsHandlerItem::Type)
	{
		QetGraphicsHandlerItem *qghi = qgraphicsitem_cast<QetGraphicsHandlerItem *>(watched);

		if(m_handler_vector.contains(qghi)) //Handler must be in m_vector_index, then we can start resize
		{
			m_vector_index = m_handler_vector.indexOf(qghi);
			if (m_vector_index != -1)
			{
				if(event->type() == QEvent::GraphicsSceneMousePress) //Click
				{
					auto *mouse = static_cast<QGraphicsSceneMouseEvent *>(event);
						//The first click selected the wire and showed this
						//handle under the pointer; Qt then hands the second
						//click of the double-click to the handle as a plain
						//press. It is still a double-click on the wire.
					if (m_last_press.isValid()
							&& m_last_press.elapsed() < QApplication::doubleClickInterval()
							&& QLineF(m_last_press_pos, mouse->scenePos()).length() < 4.0)
					{
						m_last_press.invalidate();
						editProperty();
						return true;
					}
					handlerMousePressEvent(qghi, mouse);
					return true;
				}
				else if(event->type() == QEvent::GraphicsSceneMouseMove) //Move
				{
					handlerMouseMoveEvent(qghi, static_cast<QGraphicsSceneMouseEvent *>(event));
					return true;
				}
				else if (event->type() == QEvent::GraphicsSceneMouseRelease) //Release
				{
					handlerMouseReleaseEvent(qghi, static_cast<QGraphicsSceneMouseEvent *>(event));
					return true;
				}
				else if (event->type() == QEvent::GraphicsSceneMouseDoubleClick) //Double click
				{
					editProperty();
					return true;
				}
			}
		}
	}

	return false;
}

/**
	@brief Conductor::adjustHandlerPos
	Adjust the position of the handler item
*/
void Conductor::adjustHandlerPos()
{
	if (m_handler_vector.isEmpty())
		return;

	if (m_handler_vector.size() == handlerPoints().size())
	{
		QVector <QPointF> points_vector = mapToScene(handlerPoints());
		for (int i = 0 ; i < points_vector.size() ; ++i)
			m_handler_vector.at(i)->setPos(points_vector.at(i));
	}
}

/**
	@brief Conductor::handlerMousePressEvent
	@param qghi
	@param event
*/
void Conductor::handlerMousePressEvent(QetGraphicsHandlerItem *qghi, QGraphicsSceneMouseEvent *event)
{
	Q_UNUSED(event);

		//we get the segment corresponding to the handler
	if (m_vector_index > -1)
	{
			//The first and the last segment have none, unless there are
			//only those (handlerPoints())
		const QList<ConductorSegment *> list = segmentsList();
		const int index = m_vector_index + (list.size() >= 3 ? 1 : 0);
		if (index >= list.size()) return;
		qghi->setColor(Qt::cyan);
		m_moving_segment = true;
		m_moved_segment = list.at(index);
		before_mov_text_pos_ = m_text_item -> pos();

		for(QetGraphicsHandlerItem *handler : m_handler_vector)
			if(handler != qghi)
				handler->hide();
	}
}

/**
	@brief Conductor::handlerMouseMoveEvent
	@param qghi
	@param event
*/
void Conductor::handlerMouseMoveEvent(QetGraphicsHandlerItem *qghi, QGraphicsSceneMouseEvent *event)
{
	if (m_moving_segment)
	{
			//Snap the mouse pos to grid
		QPointF pos_ = Diagram::snapToGrid(mapFromScene(event->scenePos()));

			//Position of the last point
		QPointF p = m_moved_segment -> middle();

			//Calculate the movement
		m_moved_segment -> moveX(pos_.x() - p.x());
		m_moved_segment -> moveY(pos_.y() - p.y());

			//Apply the movement
		modified_path = true;
		has_to_save_profile = true;
		segmentsToPath();
		calculateTextItemPosition();
		qghi->setPos(mapToScene(m_moved_segment->middle()));
	}
}

namespace {
		/// Whether the path runs out of its first point and straight back over itself
	bool startDoublesBack(const QList<QPointF> &p)
	{
		if (p.size() < 5) return false;
		const QPointF a = p.at(1) - p.at(0);
		const QPointF b = p.at(2) - p.at(1);
		const bool vertical = qFuzzyIsNull(a.x()) && qFuzzyIsNull(b.x());
		const bool horizontal = qFuzzyIsNull(a.y()) && qFuzzyIsNull(b.y());
		return (vertical || horizontal) && QPointF::dotProduct(a, b) < 0;
	}

	QList<QPointF> reversedPoints(const QList<QPointF> &p)
	{
		QList<QPointF> r;
		for (int i = p.size() - 1; i >= 0; --i) r << p.at(i);
		return r;
	}
}

/**
	@brief Conductor::hasDoubledBackStub
	@return whether the wire runs out of a terminal along its stub and
	straight back over it, at either end
*/
bool Conductor::hasDoubledBackStub() const
{
	const QList<QPointF> points = segmentsToPoints();
	return startDoublesBack(points) || startDoublesBack(reversedPoints(points));
}

/**
	@brief Conductor::dropDoubledBackStubs
	A wire leaves each terminal by a short stub in the direction the
	terminal faces. When a hand-dragged segment ends up level with, or
	past, the terminal, the wire runs out along the stub and straight
	back over it: a dead-end line sticks out of the terminal (forum topic
	3274). Take the stub out of the path where that happens, so the wire
	leaves the terminal on the line it was dragged to. A path that does
	not double back, which is every default one, is left as it is.
*/
void Conductor::dropDoubledBackStubs()
{
	QList<QPointF> points = segmentsToPoints();
		//Both ends are judged on the path as it is, before either is changed
	const bool atStart = startDoublesBack(points);
	const bool atEnd = startDoublesBack(reversedPoints(points));
	if (!atStart && !atEnd) return;

	if (atEnd) points.removeAt(points.size() - 2);
	if (atStart) points.removeAt(1);
		//A point the path stands on twice in a row only makes a zero-length segment
	for (int i = points.size() - 1; i > 0; --i)
		if (points.size() > 3 && points.at(i) == points.at(i - 1)) points.removeAt(i);

	pointsToSegments(points);
	modified_path = true;
	segmentsToPath();
	calculateTextItemPosition();
}

/**
	@brief Conductor::handlerMouseReleaseEvent
	@param qghi
	@param event
*/
void Conductor::handlerMouseReleaseEvent(QetGraphicsHandlerItem *qghi, QGraphicsSceneMouseEvent *event)
{
	Q_UNUSED(event);
	Q_UNUSED(qghi);

	m_vector_index = -1;

	m_moving_segment = false;
	if (has_to_save_profile)
	{
		dropDoubledBackStubs();
		saveProfile();
		has_to_save_profile = false;
	}
		//When handler is released, the conductor can have more segment than before the handler was moved
		//then we remove all handles and new ones are added
	removeHandler();
	addHandler();
}

/**
	@brief Conductor::addHandler
	Add handlers for this item
*/
void Conductor::addHandler()
{
	if (m_handler_vector.isEmpty() && scene())
	{
		m_handler_vector = QetGraphicsHandlerItem::handlerForPoint(mapToScene(handlerPoints()), QETUtils::graphicsHandlerSize(this));

		for(QetGraphicsHandlerItem *handler : m_handler_vector)
		{
			handler->setColor(Qt::blue);
			scene()->addItem(handler);
			handler->installSceneEventFilter(this);
			handler->setZValue(this->zValue()+1);
		}
	}
}

/**
	@brief Conductor::removeHandler
	Remove the handlers of this item
*/
void Conductor::removeHandler()
{
	if (!m_handler_vector.isEmpty())
	{
		qDeleteAll(m_handler_vector);
		m_handler_vector.clear();
	}
}

/**
	@brief Conductor::boundingRect
	@return
*/
QRectF Conductor::boundingRect() const
{
	QRectF br = shape().boundingRect();
	return br.adjusted(-10, -10, 10, 10);
}

/**
	@brief Conductor::shape
	@return the shape of conductor.
	The shape thickness is bigger when conductor is hovered
*/
QPainterPath Conductor::shape() const
{
		//Not drawn (see paint()), so not to be clicked either: a click
		//there goes to the symbols
	if (endsTouch())
		return QPainterPath();
	QPainterPathStroker pps;
	pps.setWidth(m_mouse_over? 5 : 1);
	pps.setJoinStyle(conductor_pen.joinStyle());

	QPainterPath shape_(pps.createStroke(path()));

	return shape_;
}

/**
	@brief Conductor::endsTouch
	@return true when the two terminals this conductor joins are on the
	same point, as when two symbols are placed against each other: the
	conductor connects them but is not drawn.
*/
bool Conductor::endsTouch() const
{
	return terminal1 && terminal2
			&& terminal1->dockConductor() == terminal2->dockConductor();
}

/**
	@brief Conductor::nearShape
	@return : An area in which it is considered a point is near this conductor.
*/
QPainterPath Conductor::nearShape() const
{
	QPainterPathStroker pps;
	pps.setWidth(1300);
	pps.setJoinStyle(conductor_pen.joinStyle());
	return pps.createStroke(path());
}

/**
	@param type Type de Segments
	@return Le nombre de segments composant le conducteur.
*/
uint Conductor::segmentsCount(QET::ConductorSegmentType type) const
{
	QList<ConductorSegment *> segments_list = segmentsList();
	if (type == QET::Both) return(segments_list.count());
	uint nb_seg = 0;
	foreach(ConductorSegment *conductor_segment, segments_list) {
		if (conductor_segment -> type() == type) ++ nb_seg;
	}
	return(nb_seg);
}

/**
	Genere une liste de points a partir des segments de ce conducteur
	@return La liste de points representant ce conducteur
*/
QList<QPointF> Conductor::segmentsToPoints() const
{
	// liste qui sera retournee
	QList<QPointF> points_list;

	// on retourne la liste tout de suite s'il n'y a pas de segments
	if (segments == nullptr) return(points_list);

	// recupere le premier point
	points_list << segments -> firstPoint();

	// parcourt les segments pour recuperer les autres points
	ConductorSegment *segment = segments;
	while(segment -> hasNextSegment()) {
		points_list << segment -> secondPoint();
		segment = segment -> nextSegment();
	}

	// recupere le dernier point
	points_list << segment -> secondPoint();

	//retourne la liste
	return(points_list);
}

/**
	Regenere les segments de ce conducteur a partir de la liste de points passee en parametre
	@param points_list Liste de points a utiliser pour generer les segments
*/
void Conductor::pointsToSegments(const QList<QPointF>& points_list) {
	// supprime les segments actuels
	deleteSegments();

	// cree les segments a partir de la liste de points
	ConductorSegment *last_segment = nullptr;
	for (int i = 0 ; i < points_list.size() - 1 ; ++ i) {
		last_segment = new ConductorSegment(points_list.at(i), points_list.at(i + 1), last_segment);
		if (!i) segments = last_segment;
	}
}

/**
	@brief Conductor::fromXml
	Load the conductor and its information from xml element
	@param dom_element
	@return true if loading succeeded else return false
*/
bool Conductor::fromXml(QDomElement &dom_element)
{
	const QUuid old_uuid = m_uuid;
		//Older project files have no conductor uuid attribute at all --
		//generate one on load, same treatment terminal uuids got when
		//that field was introduced (see terminal1/terminal2 handling in
		//toXml() below).
	m_uuid = QUuid(dom_element.attribute(QStringLiteral("uuid")));
	m_persist_uuid = !m_uuid.isNull();
	if (m_uuid.isNull()) {
			//Absent, empty or malformed: mint one. A null uuid is not a usable
			//identity -- every conductor carrying one would collide with every
			//other on the conductor table's primary key. It's runtime-only,
			//though: toXml() must not write it back out, or a legacy file
			//with no conductor uuids gets a freshly different one on every
			//single load-and-resave (see #754).
		m_uuid = QUuid::createUuid();
	}
	uuidChanged(old_uuid);

		//"nan" and "inf" parse as numbers; a non-finite position is kept at 0
	const qreal x = dom_element.attribute("x", nullptr).toDouble();
	const qreal y = dom_element.attribute("y", nullptr).toDouble();
	setPos(qIsFinite(x) ? x : 0, qIsFinite(y) ? y : 0);

	bool retval = pathFromXml(dom_element);
	if (retval && !modified_path && diagram() && diagram()->project()
			&& diagram()->project()->keepsWireShapes())
		routedPathFromXml(dom_element);

	m_text_item -> fromXml(dom_element);
	ConductorProperties pr;
	pr.fromXml(dom_element);

		//Load Sequential Values
	if (dom_element.hasAttribute("sequ_1") || dom_element.hasAttribute("sequf_1") || dom_element.hasAttribute("seqt_1") || dom_element.hasAttribute("seqtf_1") || dom_element.hasAttribute("seqh_1") || dom_element.hasAttribute("seqhf_1"))
		ConductorXmlRetroCompatibility::loadSequential(dom_element, this);
	else
		m_autoNum_seq.fromXml(dom_element.firstChildElement("sequentialNumbers"));

	m_freeze_label = dom_element.attribute("freezeLabel") == "true" ? true : false;
		//Automatic only in a project that keeps automatic connections up
		//to date: elsewhere the wire could never be selected nor removed
		//(#1837), as in files saved before that was checked, or a copy
		//pasted from such a project
	setAutomatic(dom_element.attribute(QStringLiteral("automatic")) == QLatin1String("true")
				 && diagram() && diagram()->project()
				 && diagram()->project()->liveAutoConnect());

		//Changed through the project database while its folio was not
		//built (lazy folios): the change, not what the file says
	if (diagram() && diagram()->project())
		if (const auto edited = diagram()->project()->dataBase()->takeUnbuiltWireEdit(m_uuid))
			pr = *edited;
		//The medium the file says, not the one of the terminals: opening a
		//file changes nothing, a wire saved between two nozzles stays a wire.
		//Stored here, since setProperties() leaves at once when nothing else
		//differs from the defaults of the folio
	m_properties.m_medium = pr.m_medium;
		//As are the fields of a wire a file gives to a pipe: it keeps them,
		//though it takes none
	if (pr.m_medium != TerminalData::Electrical)
		m_properties = m_properties.withElectricalFieldsOf(pr);
	setProperties(pr);
	storeProperties();
	storeLayout();
	storePath();
	storeSequence();

	return retval;
}

/**
	@brief Conductor::toXml
	Exporte les caracteristiques du conducteur sous forme d'une element XML.
	@param dom_document :
	Le document XML a utiliser pour creer l'element XML
	@param table_adr_id :
	Hash stockant les correspondances entre les ids des
	bornes dans le document XML et leur adresse en memoire
	@param shared_uuids : uuids carried by more than one symbol of the
	folio. An end on such a symbol is written by its terminal id, as for a
	terminal without uuid: by uuid it would reopen on the first symbol
	carrying it (#1408).
	@return Un element XML representant le conducteur
*/
QDomElement Conductor::toXml(QDomDocument &dom_document,
				 QHash<Terminal *,
				 int> &table_adr_id,
				 const QSet<QUuid> &shared_uuids) const
{
	QDomElement dom_element = dom_document.createElement("conductor");

	if (m_persist_uuid)
		dom_element.setAttribute("uuid", m_uuid.toString());
	dom_element.setAttribute("x", QString::number(pos().x()));
	dom_element.setAttribute("y", QString::number(pos().y()));
	
	// Terminal is uniquely identified by the uuid of the terminal and the element
	if (terminal1->uuid().isNull()
		|| shared_uuids.contains(terminal1->parentElement()->uuid())) {
		// legacy method to identify the terminal
		dom_element.setAttribute("terminal1", table_adr_id.value(terminal1)); // for backward compatibility
	} else {
		dom_element.setAttribute("element1", terminal1->parentElement()->uuid().toString());
		dom_element.setAttribute("element1_label", terminal1->parentElement()->actualLabel());
		if (terminal1->parentElement()->linkedElements().isEmpty()) {
			//
		} else {
			dom_element.setAttribute("element1_linked", terminal1->parentElement()->linkedElements().last()->actualLabel());
		}
		dom_element.setAttribute("element1_name", terminal1->parentElement()->englishName());
		dom_element.setAttribute("terminal1", terminal1->uuid().toString());
		dom_element.setAttribute("terminalname1", terminal1->name());
	}

	if (terminal2->uuid().isNull()
		|| shared_uuids.contains(terminal2->parentElement()->uuid())) {
		// legacy method to identify the terminal
		dom_element.setAttribute("terminal2", table_adr_id.value(terminal2)); // for backward compatibility
	} else {
		dom_element.setAttribute("element2", terminal2->parentElement()->uuid().toString());
		dom_element.setAttribute("element2_label", terminal2->parentElement()->actualLabel());
		if (terminal2->parentElement()->linkedElements().isEmpty()) {
			//
		} else {
			dom_element.setAttribute("element2_linked", terminal2->parentElement()->linkedElements().last()->actualLabel());
		}
		dom_element.setAttribute("element2_name", terminal2->parentElement()->englishName());
		dom_element.setAttribute("terminal2", terminal2->uuid().toString());
		dom_element.setAttribute("terminalname2", terminal2->name());
	}
	dom_element.setAttribute("freezeLabel", m_freeze_label? "true" : "false");
	if (m_automatic)
		dom_element.setAttribute(QStringLiteral("automatic"), QStringLiteral("true"));

	// on n'exporte les segments du conducteur que si ceux-ci ont
	// ete modifies par l'utilisateur
	if (modified_path)
	{
		// parcours et export des segments
		QDomElement current_segment;
		foreach(ConductorSegment *segment, segmentsList())
		{
			current_segment = dom_document.createElement("segment");
			current_segment.setAttribute("orientation", segment -> isHorizontal() ? "horizontal" : "vertical");
			current_segment.setAttribute("length", QString("%1").arg(segment -> length()));
			dom_element.appendChild(current_segment);
		}
	}
		//A wire routed automatically is saved as its two ends only and
		//routed again when the project opens, so a change to the routing
		//would draw it differently in a later version. A project that
		//keeps wire shapes also saves the path, in a <routed> block that
		//older versions do not read, with the ends it was routed between:
		//routedPathFromXml() uses it only while they are still the same
	else if (const ConductorRoutedPath saved = ownRoutedPath() ; !saved.isEmpty())
	{
		QDomElement routed = dom_document.createElement(QStringLiteral("routed"));
		routed.setAttribute(QStringLiteral("x1"), QString::number(saved.x1));
		routed.setAttribute(QStringLiteral("y1"), QString::number(saved.y1));
		routed.setAttribute(QStringLiteral("o1"), QString::number(saved.o1));
		routed.setAttribute(QStringLiteral("x2"), QString::number(saved.x2));
		routed.setAttribute(QStringLiteral("y2"), QString::number(saved.y2));
		routed.setAttribute(QStringLiteral("o2"), QString::number(saved.o2));
		for (const ConductorSegmentRow &row : saved.segments)
		{
			QDomElement current_segment = dom_document.createElement(QStringLiteral("segment"));
			current_segment.setAttribute(QStringLiteral("orientation"), row.horizontal
										 ? QStringLiteral("horizontal") : QStringLiteral("vertical"));
			current_segment.setAttribute(QStringLiteral("length"), QString("%1").arg(row.length));
			routed.appendChild(current_segment);
		}
		dom_element.appendChild(routed);
	}

	QDomElement dom_seq = m_autoNum_seq.toXml(dom_document);
	dom_element.appendChild(dom_seq);

		// Export the properties and text
	properties().toXml(dom_element);
	if(m_text_item->wasMovedByUser())
	{
		dom_element.setAttribute("userx", QString::number(m_text_item->pos().x()));
		dom_element.setAttribute("usery", QString::number(m_text_item->pos().y()));
	}
	if(m_text_item->wasRotatedByUser())
		dom_element.setAttribute("rotation", QString::number(m_text_item->rotation()));

	return(dom_element);
}

/**
	@brief Conductor::pathFromXml
	Generate the path (of the line) from xml file by checking the segments in the xml
	file
	@param e
	@return true if generate path success else return false
*/
bool Conductor::pathFromXml(const QDomElement &e) {
	const int read = segmentsFromXml(e);
	if (read < 0) {
		generateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
		return(true);
	}
	if (!read) return(false);

	modified_path = true;
	saveProfile(false);

	segmentsToPath();
	return(true);
}

/**
	@brief Conductor::segmentsFromXml
	Make the segments of this wire from the <segment> children of
	@p parent, if they run from its first end to its second.
	@return -1 if @p parent has no <segment> child, 0 if they do not fit
	the ends (the segments are left as they were), 1 if they were made
*/
int Conductor::segmentsFromXml(const QDomElement &parent) {
	QList<qreal> segments_x, segments_y;
	for (QDomNode node = parent.firstChild() ; !node.isNull() ; node = node.nextSibling()) {
		// on s'interesse aux elements XML "segment"
		QDomElement current_segment = node.toElement();
		if (current_segment.isNull() || current_segment.tagName() != "segment") continue;

		// le segment doit avoir une longueur
		if (!current_segment.hasAttribute("length")) continue;

		// cette longueur doit etre un reel
		bool ok;
		qreal segment_length = current_segment.attribute("length").toDouble(&ok);
			// toDouble() accepts "nan" and "inf". A NaN length would also pass
			// the coherence check below (every comparison with NaN is false)
			// and turn the whole path into NaN.
		if (!ok || !qIsFinite(segment_length)) continue;

		if (current_segment.attribute("orientation") == "horizontal") {
			segments_x << segment_length;
			segments_y << 0.0;
		} else {
			segments_x << 0.0;
			segments_y << segment_length;
		}
	}

	// No segment: the caller routes the wire
	if (!segments_x.size()) return(-1);

	// les longueurs recueillies doivent etre coherentes avec les positions des bornes
	// The collected lengths must be consistent with the positions of the terminals  
	qreal width = 0.0, height = 0.0;
	foreach (qreal t, segments_x) width  += t;
	foreach (qreal t, segments_y) height += t;
	QPointF t1 = terminal1 -> dockConductor();
	QPointF t2 = terminal2 -> dockConductor();
	qreal expected_width  = t2.x() - t1.x();
	qreal expected_height = t2.y() - t1.y();

	// on considere que le trajet est incoherent a partir d'une unite de difference avec l'espacement entre les bornes
	if (
		qAbs(expected_width  - width)  > 1.0 ||
		qAbs(expected_height - height) > 1.0
	) {
		qDebug() << "Conductor::fromXml : les segments du conducteur ne semblent pas coherents - utilisation d'un trajet automatique";
		return(0);
	}

	/* on recree les segments a partir des donnes XML */
	// cree la liste de points
	QList<QPointF> points_list;
	points_list << mapFromScene(t1);
	for (int i = 0 ; i < segments_x.size() ; ++ i) {
		points_list << QPointF(
			points_list.last().x() + segments_x.at(i),
			points_list.last().y() + segments_y.at(i)
		);
	}

	pointsToSegments(points_list);
	return(1);
}

/**
	@brief Conductor::routedEndsMatch
	@return true if the ends @p routed was saved with (see toXml()) are
	where this wire's ends are now, in the digits the file keeps, and face
	the same way. Anything else -- a symbol moved by a version that does not
	read <routed>, a script, an edit of the file -- means the saved path no
	longer belongs to these ends.
*/
bool Conductor::routedEndsMatch(const QDomElement &routed) const
{
	const QPointF t1 = terminal1 -> dockConductor();
	const QPointF t2 = terminal2 -> dockConductor();
	return routed.attribute(QStringLiteral("x1")) == QString::number(t1.x())
		&& routed.attribute(QStringLiteral("y1")) == QString::number(t1.y())
		&& routed.attribute(QStringLiteral("o1")) == QString::number(terminal1 -> orientation())
		&& routed.attribute(QStringLiteral("x2")) == QString::number(t2.x())
		&& routed.attribute(QStringLiteral("y2")) == QString::number(t2.y())
		&& routed.attribute(QStringLiteral("o2")) == QString::number(terminal2 -> orientation());
}

/**
	@brief Conductor::routedPathFromXml
	Draw this wire, routed automatically, as its <routed> block says it was
	drawn when it was saved, if the block is for the ends it has now. Read
	only in a project that keeps wire shapes (fromXml()). It stays a wire
	routed automatically: no profile is kept, so moving an end routes it
	again (updatePath()) and moving it back draws the saved path again
	(useRoutedPath()); Reset conductors routes it again for good.
	@param e : the <conductor> element
*/
void Conductor::routedPathFromXml(const QDomElement &e)
{
	const QDomElement routed = e.firstChildElement(QStringLiteral("routed"));
	if (routed.isNull() || !routedEndsMatch(routed)) return;
	if (segmentsFromXml(routed) != 1) return;
	rememberRoutedPath();
	segmentsToPath();
	m_routed_path = true;
}

/**
	@brief Conductor::rememberRoutedPath
	Keep the path the wire is drawn along now, and where its ends are, as
	its saved path (see useRoutedPath()).
*/
void Conductor::rememberRoutedPath()
{
	m_routed_points.clear();
	for (const QPointF &point : segmentsToPoints())
		m_routed_points << mapToScene(point);
	m_routed_end1 = terminal1 -> dockConductor();
	m_routed_end2 = terminal2 -> dockConductor();
	m_routed_o1 = terminal1 -> orientation();
	m_routed_o2 = terminal2 -> orientation();
}

/**
	@brief Conductor::useRoutedPath
	Called for every automatic routing (generateConductorPath()): if the
	wire has a saved path and the ends @p p1, @p p2 facing @p o1, @p o2 are
	the ones it was saved between, draw the saved path instead of routing.
	@return true if the saved path is drawn
*/
bool Conductor::useRoutedPath(const QPointF &p1, Qet::Orientation o1,
							  const QPointF &p2, Qet::Orientation o2)
{
	if (m_routed_points.size() < 2 || p1 != m_routed_end1 || p2 != m_routed_end2
			|| o1 != m_routed_o1 || o2 != m_routed_o2)
		return false;
		//Turned off since it was read: each version routes its own way
	if (!diagram() || !diagram()->project() || !diagram()->project()->keepsWireShapes())
		return false;
	QList<QPointF> points;
	for (const QPointF &point : std::as_const(m_routed_points))
		points << mapFromScene(point);
	pointsToSegments(points);
	segmentsToPath();
	m_routed_path = true;
	return true;
}

/**
	@brief Conductor::forgetRoutedPath
	Drop the saved path: from now on the wire is routed by this version
	(Reset conductors).
*/
void Conductor::forgetRoutedPath()
{
	m_routed_points.clear();
	m_routed_path = false;
}

/**
	@brief Conductor::savedRoute
	@return the saved path this wire remembers, for restoreSavedRoute()
*/
Conductor::SavedRoute Conductor::savedRoute() const
{
	return {m_routed_points, m_routed_end1, m_routed_end2, m_routed_o1, m_routed_o2};
}

/**
	@brief Conductor::restoreSavedRoute
	Remember @p route as this wire's saved path again (undoing Reset
	conductors), and draw it if the wire has no shape for the way its ends
	stand now and they are where the path was saved.
*/
void Conductor::restoreSavedRoute(const SavedRoute &route)
{
	m_routed_points = route.points;
	m_routed_end1 = route.end1;
	m_routed_end2 = route.end2;
	m_routed_o1 = route.o1;
	m_routed_o2 = route.o2;
		//As updatePath() routes it: a shape for its symbols standing another
		//way does not count, except in a project whose wires keep their route
	const bool automatic = !modified_path
			|| (!keepsRoute() && conductor_profiles[currentPathType()].isNull());
	if (automatic && useRoutedPath(terminal1 -> dockConductor(), terminal1 -> orientation(),
								   terminal2 -> dockConductor(), terminal2 -> orientation())) {
		storePath();
			//Its texts were placed by the path drawn until now
		calculateTextItemPosition();
	}
}

/**
	@brief Conductor::handlerPoints
	@return The points used to draw the handler square, used to modify
	the path of the conductor.
	The points stored in the QVector are the middle point of each segments that compose the conductor,
	at exception of the first and last segment because there just here to extend the terminal.
*/
QVector<QPointF> Conductor::handlerPoints() const
{
	QList <ConductorSegment *> sl = segmentsList();
	if (sl.size() >= 3)
	{
		sl.removeFirst();
		sl.removeLast();
	}

	QVector <QPointF> middle_points;

	foreach(ConductorSegment *segment, sl)
		middle_points.append(segment->middle());

	return middle_points;
}

/**
	@brief Conductor::scenePoints
	@return the corners of this wire's path, in scene coordinates
*/
QList<QPointF> Conductor::scenePoints() const
{
	QList<QPointF> points = segmentsToPoints();
	for (QPointF &point : points)
		point = mapToScene(point);
	return points;
}

/**
	@brief Conductor::automaticScenePoints
	@return the corners of the path this wire would find by itself; the
	one it has does not change
*/
QList<QPointF> Conductor::automaticScenePoints()
{
	const QList<QPointF> own = segmentsToPoints();
	const bool routed = m_routed_path;
	generateConductorPath(terminal1->dockConductor(), terminal1->orientation(),
						  terminal2->dockConductor(), terminal2->orientation());
	const QList<QPointF> result = scenePoints();
	m_routed_path = routed;
	if (own.size() > 1) {
		pointsToSegments(own);
		segmentsToPath();
	}
	return result;
}

/// @return les segments de ce conducteur
const QList<ConductorSegment *> Conductor::segmentsList() const
{
	if (segments == nullptr) return(QList<ConductorSegment *>());

	QList<ConductorSegment *> segments_vector;
	ConductorSegment *segment = segments;

	while (segment -> hasNextSegment()) {
		segments_vector << segment;
		segment = segment -> nextSegment();
	}
	segments_vector << segment;
	return(segments_vector);
}

/**
	@brief Conductor::moveSegment
	Move one segment of this conductor by (dx, dy), the same primitive
	handlerMouseMoveEvent()/handlerMouseReleaseEvent() apply on a manual
	drag -- moveX()/moveY() each silently no-op on the wrong axis or a
	static (terminal-anchored) segment, so both are always called and
	whichever applies takes effect. Unlike a drag this commits the whole
	move as a single undo step.
	@param index a segmentsList() index
	@param dx @param dy the movement, in the diagram's own coordinates
	@return false if index is out of range
*/
bool Conductor::moveSegment(int index, qreal dx, qreal dy)
{
	const QList<ConductorSegment *> segs = segmentsList();
	if (index < 0 || index >= segs.count()) return false;

	before_mov_text_pos_ = m_text_item->pos();
		//A wire that already doubled back before this move is not ours to change
	const bool doubledBack = hasDoubledBackStub();
	ConductorSegment *seg = segs.at(index);
	seg->moveX(dx);
	seg->moveY(dy);
	modified_path = true;
	segmentsToPath();
	if (!doubledBack) dropDoubledBackStubs();
	calculateTextItemPosition();
	saveProfile();
	return true;
}

/**
	@brief Conductor::canSetPathPoints
	@return whether setPathPoints() would take @p scene_points: from
	terminal1's docking point to terminal2's, every segment horizontal or
	vertical, and at least three points. Changes nothing.
*/
bool Conductor::canSetPathPoints(const QList<QPointF> &scene_points) const
{
	if (scene_points.size() < 3 || !terminal1 || !terminal2) return false;
	const auto isNear = [](const QPointF &a, const QPointF &b) {
		return qAbs(a.x() - b.x()) < 0.5 && qAbs(a.y() - b.y()) < 0.5;
	};
	if (!isNear(scene_points.first(), terminal1->dockConductor()) ||
		!isNear(scene_points.last(), terminal2->dockConductor()))
		return false;
	for (int i = 1; i < scene_points.size(); ++i) {
		const QPointF p = scene_points.at(i);
		if (qAbs(p.x() - scene_points.at(i - 1).x()) > 0.01
			&& qAbs(p.y() - scene_points.at(i - 1).y()) > 0.01)
			return false;
	}
	return true;
}

/**
	@brief Conductor::setPathPoints
	Replace this conductor's path by the one through @p scene_points, and
	push one undo step for it -- the same ChangeConductorCommand a manual
	handle drag or moveSegment() pushes, so the path is saved as a
	modified one and survives a reload.
	@param scene_points in scene coordinates, from terminal1's docking
	point to terminal2's, every segment horizontal or vertical
	@return false, changing nothing, if the points do not make such a path
	(see canSetPathPoints())
*/
bool Conductor::setPathPoints(const QList<QPointF> &scene_points)
{
	if (!canSetPathPoints(scene_points)) return false;
	QList<QPointF> points;
	for (const QPointF &p : scene_points) points << mapFromScene(p);

	before_mov_text_pos_ = m_text_item->pos();
	pointsToSegments(points);
	modified_path = true;
	segmentsToPath();
	calculateTextItemPosition();
	saveProfile();
	return true;
}

/**
	@brief Conductor::length
	@return the length of this conductor
*/
qreal Conductor::length() const{
	return path().length();
}

/**
	@return Le segment qui contient le point au milieu du conducteur
*/
ConductorSegment *Conductor::middleSegment()
{
	if (segments == nullptr) return(nullptr);

	qreal half_length = length() / 2.0;

	ConductorSegment *s = segments;
	qreal l = 0;

	while (s -> hasNextSegment()) {
		l += qAbs(s -> length());
		if (l >= half_length) break;
		s = s -> nextSegment();
	}
	// s est le segment qui contient le point au milieu du conducteur
	return(s);
}

/**
	@brief Conductor::posForText
	Calculate and return the better pos for text.
	@param flag : flag is used to know if text pos is near of
	a vertical or horizontal conductor segment.
*/
QPointF Conductor::posForText(Qt::Orientations &flag)
{
	ConductorSegment *segment        = segments;
	bool all_segments_are_vertical   = true;
	bool all_segments_are_horizontal = true;

		//Go to first segment
	while (!segment->isFirstSegment()) {
		segment = segment->previousSegment();
	}

	QPointF p1 = segment -> firstPoint(); //<First point of conductor
	ConductorSegment *longest_segment = segment; //<the longest segment of conductor.

		// check if all segments are horizontal or vertical ... first segment:
	if (segment -> firstPoint().x() != segment -> secondPoint().x())
		all_segments_are_vertical   = false;
	if (segment -> firstPoint().y() != segment -> secondPoint().y())
		all_segments_are_horizontal = false;
		// find longest segment
	while (segment -> hasNextSegment())
	{
		segment = segment -> nextSegment();
		if (segment -> firstPoint().x() != segment -> secondPoint().x())
			all_segments_are_vertical   = false;
		if (segment -> firstPoint().y() != segment -> secondPoint().y())
			all_segments_are_horizontal = false;

		if (qAbs(segment->length()) > qAbs(longest_segment -> length()))
			longest_segment = segment;
	}

	QPointF p2 = segment -> secondPoint(); //<Last point of conductor

	//If the conductor is horizontal or vertical
	//Return the point at the middle of conductor
	if (all_segments_are_vertical) { //<Vertical
		flag = Qt::Vertical;
		if (p1.y() > p2.y()) {
			p1.setY(p1.y() - (length()/2));
		} else {
			p1.setY(p1.y() + (length()/2));
		}
	} else if (all_segments_are_horizontal) { //<Horizontal
		flag = Qt::Horizontal;
		if (p1.x() > p2.x()) {
			p1.setX(p1.x() - (length()/2));
		} else {
			p1.setX(p1.x() + (length()/2));
		}
	} else { //Return the point at the middle of longest segment.
		p1 = longest_segment->middle();
		flag = (longest_segment->isHorizontal())? Qt::Horizontal : Qt::Vertical;
	}
	return p1;
}

/**
	@brief Conductor::updateTextVisibility
	Show the text of this conductor if its properties ask for it and wire
	numbers are not hidden (View > Show). With "one text per potential",
	call calculateTextItemPosition() afterwards: it hides all texts of the
	potential but the longest conductor's.
*/
void Conductor::updateTextVisibility()
{
	ShownKinds::setVisible(m_text_item,
						   m_properties.type == ConductorProperties::Multi
						   && m_properties.m_show_text
						   && !hidesPlaceholder()
						   && !markReplacesText());
}

/**
	@brief Conductor::markReplacesText
	@return true when the stroke with colour and section is shown and its
	properties ask it to stand in for the conductor's text
*/
bool Conductor::markReplacesText() const
{
	return m_properties.m_definition_mark && m_properties.m_definition_mark_hides_text;
}

/**
	@brief Conductor::hidesPlaceholder
	@return true for an automatic wire whose text is only QElectroTech's
	placeholder "_" or nothing: it would stand beside every bridge and
	corner the automatic connections make (as a "|" on an upright wire).
	Such a wire shows no text; one given a text of its own shows it.
*/
bool Conductor::hidesPlaceholder() const
{
	if (!m_automatic)
		return false;
	const QString text = m_text_item->toPlainText().trimmed();
	return text.isEmpty() || text == QLatin1String("_");
}

/**
	@brief Conductor::followDrawingStandard
	Put the text of each of @p conductors on the side the drawing standard
	asks for, where it is still on the side of the other one
	(@sa ConductorProperties::followDrawingStandard): above and to the
	left for IEC (@p iec). A text the user moved stays where it is.
	@return one undo command for all the conductors changed, not yet
	done, or nullptr when none changes
*/
QUndoCommand *Conductor::followDrawingStandard(
		const QList<Conductor *> &conductors, bool iec)
{
	auto *undo = new QUndoCommand();
	int changed = 0;
	for (Conductor *conductor : conductors)
	{
		if (!conductor)
			continue;
		ConductorProperties properties = conductor->properties();
		if (!properties.followDrawingStandard(iec))
			continue;
		QVariant old_value, new_value;
		old_value.setValue(conductor->properties());
		new_value.setValue(properties);
		new QPropertyUndoCommand(conductor, "properties",
								 old_value, new_value, undo);
		++changed;
	}
	if (!changed)
	{
		delete undo;
		return nullptr;
	}
	undo->setText(tr("Move the texts of %n wire(s) to the IEC side",
				   "undo caption", changed));
	return undo;
}

/**
	@brief Conductor::calculateTextItemPosition
	Move the text at middle of conductor (if is vertical or horizontal)
	otherwise, move conductor at the middle of the longest segment of conductor.
	If text was moved by user, this function do nothing, except check if text is near conductor.
*/
void Conductor::calculateTextItemPosition()
{
	updateDefinitionMark();
	updateEndLabels();
	if (!m_text_item || !diagram() || m_properties.type != ConductorProperties::Multi)
		return;

	if (diagram() -> defaultConductorProperties.m_one_text_per_folio == true &&
		relatedPotentialConductors(false).size() > 0)
	{

		Conductor *longest_conductor = longestConductorInPotential(this);

			//This conductor isn't the longest conductor?
			//We call calculateTextItemPosition for the longest conductor
		if(longest_conductor != this)
		{
			longest_conductor -> calculateTextItemPosition();
			return;
		}

			//At this point this conductor is the longest conductor we hide all text of conductor_list
		foreach (Conductor *c, relatedPotentialConductors(false)) {
					ShownKinds::setVisible(c -> textItem(), false);
		}
			//Make sure text item is visible, unless wire numbers are hidden
			//(View > Show)
		ShownKinds::setVisible(m_text_item, !hidesPlaceholder() && !markReplacesText());
	}

		//position
	if (m_text_item -> wasMovedByUser())
	{
			//Text field was moved by user:
			//we check if text field is yet  near the conductor
		QPointF text_item_pos = m_text_item -> pos();
		QPainterPath near_shape = nearShape();
		if (!near_shape.contains(text_item_pos)) {
			m_text_item -> setPos(movePointIntoPolygon(text_item_pos, near_shape));
		}
	}
	else
	{
			//Position and rotation of text is calculated.
		Qt::Orientations rotation;
		QPointF text_pos = posForText(rotation);
		const QPointF anchor = text_pos;

		if (!m_text_item -> wasRotatedByUser())
		{
			rotation == Qt::Vertical ? m_text_item -> setRotation(m_properties.verti_rotate_text):
									   m_text_item -> setRotation(m_properties.horiz_rotate_text);
		}

			//Adjust the position of text if his rotation
			//is 0° or 270°, to be exactly centered to the conductor
		if (m_text_item -> rotation() == 0)
		{
			text_pos.rx() -= m_text_item -> boundingRect().width()/2;
			if(m_properties.m_horizontal_alignment == Qt::AlignTop)
				text_pos.ry() -= m_text_item->boundingRect().height();
		}
		else if (m_text_item -> rotation() == 270)
		{
			text_pos.ry() += m_text_item -> boundingRect().width()/2;
			if(m_properties.m_vertical_alignment == Qt::AlignLeft)
				text_pos.rx() -= m_text_item->boundingRect().height();
		}

		m_text_item -> setPos(text_pos);

			//Ensure text item does not collide with this conductor
		while (m_text_item->collidesWithItem(this))
		{
			if(rotation == Qt::Vertical)
			{
				if(m_properties.m_vertical_alignment == Qt::AlignRight)
					m_text_item->setX(m_text_item->x()+1);
				else if (m_properties.m_vertical_alignment == Qt::AlignLeft)
					m_text_item->setX(m_text_item->x()-1);
				else
					return; //avoid infinite loop
			}
			else if (rotation == Qt::Horizontal)
			{
				if(m_properties.m_horizontal_alignment == Qt::AlignTop)
					m_text_item->setY(m_text_item->y()-1);
				else if (m_properties.m_horizontal_alignment == Qt::AlignBottom)
					m_text_item->setY(m_text_item->y()+1);
				else
					return; //avoid infinite loop
			}
		}
			//IEC 61082-1 (7.1.3.5): a text must not cross a line
		if (diagram()->project() && diagram()->project()->wireTextsClear())
			slideTextOffOtherWires(anchor, rotation);
	}
		//and this conductor must not lie over the texts of the others
	if (diagram()->project() && diagram()->project()->wireTextsClear())
		placeTextsCrossed();
}

namespace {
		/// Whether one of the drawn segments of @p conductor, in the
		/// scene, crosses or touches @p rect
	bool segmentsCross(const Conductor *conductor, const QRectF &rect)
	{
		if (conductor->endsTouch())
			return false;
		for (ConductorSegment *segment : conductor->segmentsList())
		{
			const QPointF a = conductor->mapToScene(segment->firstPoint());
			const QPointF b = conductor->mapToScene(segment->secondPoint());
			if (qMax(a.x(), b.x()) < rect.left() || qMin(a.x(), b.x()) > rect.right()
				|| qMax(a.y(), b.y()) < rect.top() || qMin(a.y(), b.y()) > rect.bottom())
				continue;
			return true;
		}
		return false;
	}

		/// Set while the texts crossed by a wire are placed again, so that
		/// placing them does not in turn place others
	bool placing_crossed_texts = false;
}

/**
	@brief Conductor::textClearance
	@return the gap, in scene units, kept between a wire text placed
	automatically and the lines and texts around it: 0.75 mm (IEC 61082-1,
	7.1.3.5), at the project's scale when it is drawn to scale, else at the
	2 px/mm of a project in pixels (as DimensionItem)
*/
qreal Conductor::textClearance() const
{
	const QETProject *project = diagram() ? diagram()->project() : nullptr;
	const qreal px_per_mm = project && project->paperPxPerMm() > 0
			? project->paperPxPerMm() : 2;
	return 0.75 * px_per_mm;
}

/**
	@brief Conductor::textCrossesOtherWires
	@return true when the written part of this conductor's text, with
	textClearance() around it, crosses or touches a drawn wire of another
	potential on its folio. A text may lie over the wires of its own
	potential, which have the same number.
	@param potential : the conductors of this one's potential, worked out
	on the first need and kept for the next call
*/
bool Conductor::textCrossesOtherWires(
		std::optional<QSet<Conductor *>> &potential)
{
	if (!diagram() || !m_text_item)
		return false;
	const qreal gap = textClearance();
	const QRectF rect = m_text_item->mapRectToScene(
				m_text_item->writtenRect()).adjusted(-gap, -gap, gap, gap);
		//The drawn lines, not shape(): that one is wider under the mouse
	for (QGraphicsItem *item
		 : diagram()->items(rect, Qt::IntersectsItemBoundingRect))
	{
		auto *other = qgraphicsitem_cast<Conductor *>(item);
		if (!other || other == this || !segmentsCross(other, rect))
			continue;
			//Worked out only when needed: it walks the whole potential
		if (!potential)
			potential = relatedPotentialConductors(false);
		if (!potential->contains(other))
			return true;
	}
	return false;
}

/**
	@brief Conductor::textCoversSymbols
	@return true when the written part of this conductor's text, with
	textClearance() around it, overlaps the drawing of a symbol or one of
	its shown texts on its folio. The corners that join wires are not
	symbols.
*/
bool Conductor::textCoversSymbols() const
{
	if (!diagram() || !m_text_item)
		return false;
	const qreal gap = textClearance();
	const QRectF rect = m_text_item->mapRectToScene(
				m_text_item->writtenRect()).adjusted(-gap, -gap, gap, gap);
	for (QGraphicsItem *item
		 : diagram()->items(rect, Qt::IntersectsItemBoundingRect))
	{
		if (!item->isVisible())
			continue;
		if (auto *element = qgraphicsitem_cast<Element *>(item))
		{
			if (!element->isCorner()
				&& element->mapRectToScene(element->drawingRect()).intersects(rect))
				return true;
		}
		else if (auto *text = qgraphicsitem_cast<DynamicElementTextItem *>(item))
		{
			if (!text->toPlainText().trimmed().isEmpty()
				&& text->mapRectToScene(text->writtenRect()).intersects(rect))
				return true;
		}
	}
	return false;
}

/**
	@brief Conductor::placeTextsCrossed
	With the texts kept off other wires, place again the texts placed
	automatically that this conductor now crosses: those of wires drawn
	before it, or that it was moved over.
*/
void Conductor::placeTextsCrossed()
{
	if (placing_crossed_texts || !diagram() || endsTouch())
		return;
	const qreal gap = textClearance();
	const QRectF bounds = mapToScene(path().boundingRect()).boundingRect()
			.adjusted(-gap, -gap, gap, gap);
	QList<Conductor *> crossed;
	for (QGraphicsItem *item
		 : diagram()->items(bounds, Qt::IntersectsItemBoundingRect))
	{
		auto *text = qgraphicsitem_cast<ConductorTextItem *>(item);
		if (!text || text->wasMovedByUser() || !text->isVisible())
			continue;
		Conductor *owner = text->parentConductor();
		if (!owner || owner == this || crossed.contains(owner))
			continue;
		if (segmentsCross(this, text->mapRectToScene(text->writtenRect())
						  .adjusted(-gap, -gap, gap, gap)))
			crossed << owner;
	}
	placing_crossed_texts = true;
	for (Conductor *owner : crossed)
		owner->calculateTextItemPosition();
	placing_crossed_texts = false;
}

/**
	@brief Conductor::slideTextOffOtherWires
	When the text placed automatically crosses another wire, or covers a
	symbol or a symbol's text, closer than textClearance(), slide it along
	the straight stretch of this conductor it stands beside, 5 px at a
	time on either side, to the nearest place where it is clear of all of
	them and stays beside the stretch. With no such place, the nearest
	place clear of the other wires only, a text across a wire being the
	worse fault; with none either it stays where it was.
	A symbol moved onto the text later does not move it: only placing
	this wire again does (a new path, a new text, the option switched on,
	the project's scale, opening the project).
	@param anchor : the point of the conductor the text was placed at
	@param orientation : of the stretch the text stands beside
*/
void Conductor::slideTextOffOtherWires(const QPointF &anchor,
									   Qt::Orientations orientation)
{
	std::optional<QSet<Conductor *>> potential;
	const auto blocked = [&] {
		return textCrossesOtherWires(potential) || textCoversSymbols();
	};
	if (!m_text_item->isVisible()
		|| m_text_item->toPlainText().trimmed().isEmpty()
		|| !blocked())
		return;
	const bool horizontal = orientation == Qt::Horizontal;
	const auto along = [horizontal](const QPointF &p) {
		return horizontal ? p.x() : p.y();
	};
	const auto across = [horizontal](const QPointF &p) {
		return horizontal ? p.y() : p.x();
	};
		//The stretch: the segment under the anchor and those in line
		//with it on either side
	const auto inLine = [&](ConductorSegment *segment) {
		return segment
			&& (horizontal ? segment->isHorizontal() : segment->isVertical())
			&& qAbs(across(segment->firstPoint()) - across(anchor)) <= 0.5;
	};
	ConductorSegment *under = nullptr;
	for (ConductorSegment *segment : segmentsList())
	{
		const qreal a = along(segment->firstPoint());
		const qreal b = along(segment->secondPoint());
		if (inLine(segment) && along(anchor) >= qMin(a, b) - 0.5
			&& along(anchor) <= qMax(a, b) + 0.5)
		{
			under = segment;
			break;
		}
	}
	if (!under)
		return;
	qreal low = along(under->firstPoint());
	qreal high = low;
	const auto take = [&](ConductorSegment *segment) {
		const qreal a = along(segment->firstPoint());
		const qreal b = along(segment->secondPoint());
		low = qMin(low, qMin(a, b));
		high = qMax(high, qMax(a, b));
	};
	take(under);
	for (ConductorSegment *other = under->previousSegment() ; inLine(other) ;
		 other = other->previousSegment())
		take(other);
	for (ConductorSegment *other = under->nextSegment() ; inLine(other) ;
		 other = other->nextSegment())
		take(other);

	const QPointF start = m_text_item->pos();
	const QRectF written = m_text_item->mapRectToParent(
				m_text_item->writtenRect());
	const qreal min_shift = low - along(written.topLeft());
	const qreal max_shift = high - along(written.bottomRight());
	const qreal step = 5;
	const int steps = qCeil(qMax(qAbs(min_shift), qAbs(max_shift)) / step);
	std::optional<QPointF> clear_of_wires;
	if (!textCrossesOtherWires(potential))
		clear_of_wires = start;
	for (int k = 1 ; k <= steps ; ++k)
	{
		for (const qreal shift : {k * step, -k * step})
		{
			if (shift < min_shift || shift > max_shift)
				continue;
			m_text_item->setPos(start + (horizontal ? QPointF(shift, 0)
													: QPointF(0, shift)));
			if (!blocked())
				return;
			if (!clear_of_wires && !textCrossesOtherWires(potential))
				clear_of_wires = m_text_item->pos();
		}
	}
	m_text_item->setPos(clear_of_wires.value_or(start));
}

/**
	@brief Conductor::cornerChain
	@return this conductor and those joined to it through corners only,
	with the same colour and section: one run of wire, ending at a
	terminal of anything else (a T-junction, a device) or where the wire
	changes
*/
QList<Conductor *> Conductor::cornerChain()
{
	QList<Conductor *> chain {this};
	for (int i = 0 ; i < chain.size() ; ++i)
	{
		Conductor *c = chain.at(i);
		for (Terminal *end : {c->terminal1, c->terminal2})
		{
			if (!end || !end->parentElement() || !end->parentElement()->isCorner())
				continue;
			for (Terminal *other : end->parentElement()->terminals())
				for (Conductor *next : other->conductors())
					if (!chain.contains(next)
					    && next->m_properties.m_wire_color == c->m_properties.m_wire_color
					    && next->m_properties.m_wire_section == c->m_properties.m_wire_section)
						chain << next;
		}
	}
	return chain;
}

/**
	@brief Conductor::updateDefinitionMark
	Show, move or remove the stroke with this conductor's colour and
	section, as its properties ask. A run turned by corners shows one
	stroke, on its longest conductor that asks for one.
*/
void Conductor::updateDefinitionMark()
{
		//Taken off the folio: its terminals no longer list it, the run it
		//was part of shows its stroke on another conductor
	if (!scene()) {
		delete m_definition_mark;
		m_definition_mark = nullptr;
		const QList<Conductor *> run = cornerChain();
		for (Conductor *c : run)
			if (c != this && c->scene())
				c->updateDefinitionMark();
		return;
	}
	const auto wants = [](const Conductor *c) {
		return c->m_properties.m_definition_mark
			&& c->m_properties.type == ConductorProperties::Multi;
	};
	Conductor *shown = nullptr;
	const QList<Conductor *> chain = cornerChain();
	for (Conductor *c : chain)
		if (wants(c) && (!shown || c->length() > shown->length()))
			shown = c;

	for (Conductor *c : chain)
	{
		if (c != shown) {
			delete c->m_definition_mark;
			c->m_definition_mark = nullptr;
		} else if (!c->m_definition_mark) {
			c->m_definition_mark = new ConductorDefinitionMark(c);
		} else {
			c->m_definition_mark->refresh();
		}
	}
}

/**
	@brief Conductor::updateEndLabels
	Show, refresh or remove the conductor's text at each of its ends, as
	its properties ask.
*/
void Conductor::updateEndLabels()
{
	const bool wanted = scene() && m_text_item
			&& m_properties.m_end_labels
			&& m_properties.type == ConductorProperties::Multi;
	if (!wanted) {
		delete m_end_labels;
		m_end_labels = nullptr;
	} else if (!m_end_labels) {
		m_end_labels = new ConductorEndLabels(this);
	} else {
		m_end_labels->refresh();
	}
}


/**
	Sauvegarde le profil courant du conducteur pour l'utiliser ulterieurement
	dans priv_modifieConductor.
	Save the current conductors profile for later use in priv_modifieConductor.
*/
void Conductor::saveProfile(bool undo) {
	Qt::Corner current_path_type = currentPathType();
	ConductorProfile old_profile(conductor_profiles[current_path_type]);
	conductor_profiles[current_path_type].fromConductor(this);
	Diagram *dia = diagram();
	if (undo && dia) {
		ChangeConductorCommand *undo_object = new ChangeConductorCommand(
			this,
			old_profile,
			conductor_profiles[current_path_type],
			current_path_type
		);
		undo_object -> setConductorTextItemMove(before_mov_text_pos_, m_text_item -> pos());
		dia -> undoStack().push(undo_object);
	}
}

/**
	@param value1 Premiere valeur
	@param value2 Deuxieme valeur
	@return 1 si les deux valeurs sont de meme signe, -1 sinon
*/
int Conductor::getCoeff(const qreal &value1, const qreal &value2) {
	return(getSign(value1) * getSign(value2));
}

/**
	@param value valeur
	@return 1 si valeur est negatif, 1 s'il est positif ou nul
*/
int Conductor::getSign(const qreal &value) {
	return(value < 0 ? -1 : 1);
}

/**
	Applique un nouveau profil a ce conducteur
	@param cp Profil a appliquer a ce conducteur
	@param path_type Type de trajet pour lequel ce profil convient
*/
void Conductor::setProfile(const ConductorProfile &cp, Qt::Corner path_type) {
	conductor_profiles[path_type] = cp;
	if (keepsRoute()) {
		applyKeptRoute();
		return;
	}
	// si le type de trajet correspond a l'actuel
	if (currentPathType() == path_type) {
		if (conductor_profiles[path_type].isNull()) {
			generateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
			modified_path = hasShape(conductor_profiles);
			storePath();
		} else {
			updateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
			modified_path = true;
			storePath();
		}
		if (type() == ConductorProperties::Multi) {
			calculateTextItemPosition();
		}
	}
}

/// @return le profil de ce conducteur
ConductorProfile Conductor::profile(Qt::Corner path_type) const
{
	return(conductor_profiles[path_type]);
}

/**
	@brief Conductor::refreshText
	Refresh the text of this conductor.
	recalculate and set the text according to the formula.
*/
void Conductor::refreshText()
{
	if (m_freeze_label)
	{
		m_text_item->setPlainText(m_properties.text);
	}
	else
	{
		if (!m_properties.m_formula.isEmpty())
		{
			if (diagram())
			{
				autonum::sequentialNumbers numbers = m_autoNum_seq;
				QString text = autonum::AssignVariables::formulaToLabel(m_properties.m_formula, numbers, diagram(), nullptr, this);
				m_properties.text = text;
				m_text_item->setPlainText(text);
			}
			else
			{
				m_properties.text = m_properties.m_formula;
				m_text_item->setPlainText(m_properties.text);
			}
			storeProperties();
		}
		else
		{
			m_text_item->setPlainText(m_properties.text);
		}
	}
}

void Conductor::setPath(const QPainterPath &path)
{
	if(path == m_path)
		return;

	prepareGeometryChange();
	m_path = path;
	conductorGeometryChanged();
	update();
}

QPainterPath Conductor::path() const
{
	return m_path;
}

/**
	@brief Conductor::setPropertyToPotential
	@param property
	@param only_text
	Set property to conductor and every conductors in
	the same potential of conductor.
	If only_text is true only formula, text,
	function and tension/protocol is set
	to other conductor in the same potential,
	the other values of property stay unmodified

	A name written over the potential stays on the folio it is written on
	in a project chaining its reports by the wire function
	(QETProject::chainsByWireFunction): the folio report links of the
	potential go before the name is written
	(QETProject::dissolveReportLinksOfPotential) and the chaining makes
	them again with the new name (QETProject::reportKeySourceChanged).
	A project chaining by the label of its reports, or not at all, is
	left as it was.
*/
void Conductor::setPropertyToPotential(const ConductorProperties &property,
					   bool only_text)
{
	QETProject *project = diagram() ? diagram()->project() : nullptr;
	const bool renames = property.m_function != properties().m_function;
	const bool stop_at_report_links = renames && project
			&& project->chainsByWireFunction();
	if (stop_at_report_links) {
		project->dissolveReportLinksOfPotential(this);
	}
	QSet <Conductor *> potential_list = relatedPotentialConductors(
				true, nullptr, false, stop_at_report_links);
	setProperties(property);

	foreach (Conductor *other_conductor, potential_list)
	{
			//A core of a cable takes section, colour and type from its
			//cable: no property of the potential is copied over it
		if (!other_conductor->properties().m_cable_uuid.isNull()) {
			continue;
		}
		if (only_text)
		{
			ConductorProperties other_properties = other_conductor->properties();
			other_properties.m_formula = m_properties.m_formula;
			other_properties.text = m_properties.text;
			other_properties.m_function = m_properties.m_function;
			other_properties.m_potential_type = m_properties.m_potential_type;
			other_properties.m_tension_protocol = m_properties.m_tension_protocol;
			other_properties.m_wire_color = m_properties.m_wire_color;
			if (!m_properties.m_section_from_cable)
				other_properties.m_wire_section = m_properties.m_wire_section;
			other_conductor->setProperties(other_properties);
		}
		else
		{
				//The block of a global overwrite is this wire's own:
				//an edit reaching it from elsewhere gives it the
				//values, never the mark of the wire it came from and
				//never its own one away
			ConductorProperties spread = property;
			spread.m_block_global_overwrite =
				other_conductor->properties().m_block_global_overwrite;
				//Nor what the cable of this wire says of its core
			spread.keepCableOf(other_conductor->properties());
			other_conductor->setProperties(spread);
		}
	}
}

/**
	@brief Conductor::setProperties
	Set the properties of this conductor. Its medium is kept: the defaults
	of the folio, the properties of a potential or of another wire never
	turn a wire into a pipe or back.
	@param properties : properties
*/
void Conductor::setProperties(const ConductorProperties &properties)
{
	ConductorProperties property = properties;
	property.m_medium = m_properties.m_medium;
		//A conductor of another medium takes none of the wire fields
		//(cable, definition mark, single-line symbols, wire color...)
	if (property.m_medium != TerminalData::Electrical)
		property = property.withElectricalFieldsOf(m_properties);
	if (m_properties == property) return;

		//The run this conductor was part of, which may part now
	const QList<Conductor *> old_run = cornerChain();
	QString formula = m_properties.m_formula;
	const QString function = m_properties.m_function;
	m_properties = property;

	if (!m_properties.m_formula.isEmpty())
	{
		if (diagram())
		{
			autonum::sequentialNumbers numbers = m_autoNum_seq;
			QString text = autonum::AssignVariables::formulaToLabel(m_properties.m_formula, numbers, diagram(), nullptr, this);
			m_properties.text = text;
		}
		else if (m_properties.text.isEmpty())
		{
			m_properties.text = m_properties.m_formula;
		}

		setUpConnectionForFormula(formula, m_properties.m_formula);
	}

	m_text_item->setPlainText(m_properties.text);
	QFont font = m_text_item->font();
	font.setPointSize(m_properties.text_size);
	m_text_item->setFont(font);
	m_text_item->setColor(m_properties.text_color);

	updateTextVisibility();
	calculateTextItemPosition();
	for (Conductor *c : old_run)
		if (c != this)
			c->updateDefinitionMark();
	update();
		//What a strip above this wire draws of it changed with the
		//three fields
	if (diagram()) diagram()->refreshTerminalStrips();
	if (Terminal::takesConductorColor()) {
		if (terminal1) terminal1->update();
		if (terminal2) terminal2->update();
	}

	storeProperties();
	if (m_properties.m_function != function) {
		emit functionChanged(this);
	}
	emit propertiesChange();
}

/**
	@brief Conductor::properties
	@return the properties of this Conductor
*/
ConductorProperties Conductor::properties() const
{
	if (projectDataBase *store = placedStore())
		return store->conductorProperties(m_uuid);
	return(m_properties);
}

/**
	@brief Conductor::placedStore
	@return the project database holding this wire's properties
	or nullptr if it is not placed in a
	project, or shares its uuid with another wire for the moment a copy
	takes to get its own
*/
projectDataBase *Conductor::placedStore() const
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	projectDataBase *store = project ? project->dataBase() : nullptr;
	return store && store->hasConductorProperties(m_uuid)
			&& store->placedConductorCount(m_uuid) == 1 ? store : nullptr;
}

/**
	@brief Conductor::storeProperties
	Write this wire's properties to its project's store, once it is placed:
	every change of a placed wire's properties comes through here.
*/
void Conductor::storeProperties()
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	if (project && project->dataBase() && project->dataBase()->hasConductorProperties(m_uuid))
		project->dataBase()->conductorPropertiesStored(this, m_properties);
}

/**
	@brief Conductor::ownLayout
	@return where this wire sits and how its text was placed, as toXml()
	writes them
*/
ConductorLayout Conductor::ownLayout() const
{
	ConductorLayout layout;
	layout.x = pos().x();
	layout.y = pos().y();
	layout.freeze_label = m_freeze_label;
	if (m_text_item) {
		if (m_text_item->wasMovedByUser())
			layout.text_pos = m_text_item->pos();
		if (m_text_item->wasRotatedByUser())
			layout.text_rotation = m_text_item->rotation();
	}
	return layout;
}

/**
	@brief Conductor::storeLayout
	Write this wire's layout to its project's store, once it is placed.
*/
void Conductor::storeLayout()
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	projectDataBase *store = project ? project->dataBase() : nullptr;
	if (store && store->hasConductorProperties(m_uuid) && store->placedConductorCount(m_uuid) == 1)
		store->storeConductorLayout(m_uuid, ownLayout());
}

/**
	@brief Conductor::ownPath
	@return the segments toXml() writes for this wire, with the lengths as
	written there (six significant digits); none if the user did not reshape it
*/
ConductorPath Conductor::ownPath() const
{
	ConductorPath path;
	if (!modified_path) return path;
	for (const ConductorSegment *segment = segments ; segment ; segment = segment -> hasNextSegment() ? segment -> nextSegment() : nullptr)
		path.append({segment -> isHorizontal(), savedSegmentLength(segment -> length())});
	return path;
}

/**
	@brief Conductor::ownRoutedPath
	@return the saved path toXml() writes for this wire: the ends it is
	routed between and its segments, with the lengths as written there. None
	if the user reshaped it (its <segment> children say it all) or its
	project does not keep wire shapes.
*/
ConductorRoutedPath Conductor::ownRoutedPath() const
{
	ConductorRoutedPath routed;
	if (modified_path || !segments || !diagram() || !diagram()->project()
			|| !diagram()->project()->keepsWireShapes())
		return routed;
	const QPointF t1 = terminal1 -> dockConductor();
	const QPointF t2 = terminal2 -> dockConductor();
	routed.x1 = savedCoordinate(t1.x()); routed.y1 = savedCoordinate(t1.y());
	routed.x2 = savedCoordinate(t2.x()); routed.y2 = savedCoordinate(t2.y());
	routed.o1 = terminal1 -> orientation(); routed.o2 = terminal2 -> orientation();
	for (const ConductorSegment *segment = segments ; segment ; segment = segment -> hasNextSegment() ? segment -> nextSegment() : nullptr)
		routed.segments.append({segment -> isHorizontal(), savedSegmentLength(segment -> length())});
	return routed;
}

/**
	@brief Conductor::storePath
	Write this wire's segments to its project's store, once it is placed.
	Called wherever the segments are rebuilt (segmentsToPath()) and wherever
	the wire stops being a reshaped one without that.
*/
void Conductor::storePath()
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	projectDataBase *store = project ? project->dataBase() : nullptr;
	if (store && store->hasConductorProperties(m_uuid) && store->placedConductorCount(m_uuid) == 1) {
		store->storeConductorPath(m_uuid, ownPath());
		store->storeConductorRouted(m_uuid, ownRoutedPath());
	}
}

/**
	@brief Conductor::newUuid
	Make a new uuid for this conductor; its stored properties and its row
	follow it.
*/
void Conductor::newUuid()
{
	setUuid(QUuid::createUuid());
}

/**
	@brief Conductor::setUuid
	@param uuid : the uuid of this conductor, saved from now on
*/
void Conductor::setUuid(const QUuid &uuid)
{
	const QUuid old_uuid = m_uuid;
	m_uuid = uuid;
	m_persist_uuid = true;
	uuidChanged(old_uuid);
}

/**
	@brief Conductor::uuidChanged
	Tell the project's store this placed wire's uuid changed from
	@p old_uuid (a paste renews it, a file gives it).
*/
void Conductor::uuidChanged(const QUuid &old_uuid)
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	if (project && project->dataBase())
		project->dataBase()->conductorUuidChanged(this, old_uuid);
}

/**
	@brief Conductor::setCableReference
	Record the cable core this conductor shows, together with the label
	that assignment generates. Called only by CableManager, which works
	the values out from the cable itself: the user never types them.
	@param label the generated cable field, e.g. "15W1:br", empty to
	detach the conductor from its cable
	@param cable_uuid the cable this conductor is a core of
	@param slot which core of that cable it shows, -1 when none
	@param section the cross-section the cable gives its cores, empty when
	it gives none
*/
void Conductor::setCableReference(const QString &label,
								  const QUuid &cable_uuid,
								  int slot,
								  const QString &section)
{
		//A cable is made of wires: a pipe or a signal is no core
	if (m_properties.m_medium != TerminalData::Electrical) return;
	const bool has_section = !cable_uuid.isNull() && !section.isEmpty();
	const bool other_cable = m_properties.m_cable_uuid != cable_uuid;
	const bool same_core = m_properties.m_cable == label
		&& m_properties.m_cable_uuid == cable_uuid
		&& m_properties.m_cable_slot == slot;
	if (same_core && m_properties.m_section_from_cable == has_section
		&& (!has_section || m_properties.m_wire_section == section)) {
		return;
	}

	const QString section_before = m_properties.m_wire_section;
	const QString text_before = m_properties.text;
		//The section the wire holds of its own, under the cable's or not
	QString own = m_properties.m_section_from_cable
			? m_properties.m_section_under_cable : m_properties.m_wire_section;
	m_properties.m_cable = label;
	m_properties.m_cable_uuid = cable_uuid;
	m_properties.m_cable_slot = slot;
		//Becoming a core: what the three fields showed until now was
		//the wire's own value -- the cable says what its cores are from
		//now on, so the fields show nothing rather than a wrong value.
		//A core only given a new label keeps a section it holds under
		//its cable's
	if (!same_core && !cable_uuid.isNull()) {
		m_properties.m_wire_color.clear();
		m_properties.m_conductor_type.clear();
		if (other_cable || !m_properties.m_section_from_cable)
			own.clear();
	}
		//The cable's section is shown over the wire's own, which comes
		//back when the cable's goes: undoing the cable's section gives
		//back what the core showed, and so does a reopened project
	if (has_section) {
		m_properties.m_wire_section = section;
		m_properties.m_section_from_cable = true;
		m_properties.m_section_under_cable = own;
	} else {
		m_properties.m_wire_section = own;
		m_properties.m_section_from_cable = false;
		m_properties.m_section_under_cable.clear();
	}
	storeProperties();
		//A wire number written with %ws (section) or %wb (cable) shows
		//what the cable now says, as setProperties() would compute it:
		//the formula reads the stored properties, written just above.
		//A frozen number stays as it is (@see refreshText)
	if (!m_freeze_label && !m_properties.m_formula.isEmpty() && diagram()
			&& (m_properties.m_wire_section != section_before || !same_core)) {
		autonum::sequentialNumbers numbers = m_autoNum_seq;
		m_properties.text = autonum::AssignVariables::formulaToLabel(
					m_properties.m_formula, numbers, diagram(), nullptr, this);
	}
	if (m_properties.text != text_before) {
		m_text_item->setPlainText(m_properties.text);
		calculateTextItemPosition();
		storeProperties();
	}
	if (m_properties.m_wire_section != section_before) {
		updateDefinitionMark();
	}
		//Becoming a core of a cable, or ceasing to be one, changes what
		//the terminal strip above this wire draws of it
	if (diagram()) diagram()->refreshTerminalStrips();
	emit propertiesChange();
}

/**
	@return true si le conducteur est mis en evidence
*/
Conductor::Highlight Conductor::highlight() const
{
	return(must_highlight_);
}

/**
	@param hl true pour mettre le conducteur en evidence, false sinon
*/
void Conductor::setHighlighted(Conductor::Highlight hl) {
	must_highlight_ = hl;
	update();
}

/**
	@brief Conductor::displayedTextChanged
	Update the properties (text) of this conductor and other conductors
	at the same potential of this conductor.
*/
void Conductor::displayedTextChanged()
{
	QVariant old_value, new_value;
	old_value.setValue(m_properties);
	ConductorProperties new_properties(m_properties);
	new_properties.m_formula = m_text_item->toPlainText();
	new_properties.text = m_text_item->toPlainText();
	new_value.setValue(new_properties);


	QUndoCommand *undo = new QUndoCommand(tr("Edit conductor properties", "undo caption"));
	new QPropertyUndoCommand(this, "properties", old_value, new_value, undo);

	if (!relatedPotentialConductors().isEmpty())
	{
		int reached = 0;
		foreach (Conductor *potential_conductor, relatedPotentialConductors())
		{
				//A core of a cable keeps what its cable says: the text
				//entered on one side of a terminal does not run over it
				//and write the cable's own field away
			if (!potential_conductor->properties().m_cable_uuid.isNull()) {
				continue;
			}
				//A conductor blocking a global overwrite keeps the label
				//it holds, the way it keeps every other value typed on
				//another wire of the potential
				//@see ConductorPropertiesDialog
			if (potential_conductor->properties().m_block_global_overwrite) {
				continue;
			}
			old_value.setValue(potential_conductor->properties());
			ConductorProperties new_properties = potential_conductor->properties();
			new_properties.m_formula = m_text_item->toPlainText();
			new_properties.text = m_text_item->toPlainText();
			new_value.setValue(new_properties);
			new QPropertyUndoCommand (potential_conductor, "properties", old_value, new_value, undo);
			++reached;
		}
		if (reached) {
			undo->setText(tr("Edit the properties of several conductors", "undo caption"));
		}
	}

	diagram()->undoStack().push(undo);
}


Conductor *Conductor::firstWire(const QList<Conductor *> &conductors)
{
	for (Conductor *c : conductors) {
		if (c->medium() == TerminalData::Electrical) {
			return c;
		}
	}
	return nullptr;
}

/**
	@brief Conductor::relatedPotentialConductors
	Return all conductors at the same potential of this conductor,
	this conductor isn't part of the returned QSet.
	@param all_diagram : if true search in all diagram of the project,
	false search only in the parent diagram of this conductor
	@param t_list : a list of terminal already found for this potential.
	@param ignore_function_separation : if true, a terminal element whose
	function separation is enabled does not stop the search, and the
	conductors of both its sides are returned as one potential. Only
	functionSeparatedConductors() passes true.
	@param stop_at_report_links : if true, a folio report does not join
	its two wires: a name written over the potential stays on the folio
	it was written on (QETProject::chainsByWireFunction)
	A potential is electrical: a conductor of another medium (a pipe, a
	signal) has none, and the search never goes through one, even when it
	shares a terminal with an electrical wire.
	@sa functionSeparatedConductors
	@return  a QSet of conductor at the same potential.
*/
QSet<Conductor *> Conductor::relatedPotentialConductors(const bool all_diagram,
							QList <Terminal *> *t_list,
							const bool ignore_function_separation,
							const bool stop_at_report_links)
{
	if (medium() != TerminalData::Electrical) {
		return {};
	}

	bool declar_t_list = false;
	if (t_list == nullptr)
	{
		declar_t_list = true;
		t_list = new QList <Terminal *>;
	}

	QSet <Conductor *> other_conductors;
	QList <Terminal *> this_terminal;
	this_terminal << terminal1 << terminal2;

		// Return all conductors of terminal 1 and 2
	for (Terminal *terminal : this_terminal)
	{
		if (!t_list->contains(terminal))
		{
			t_list->append(terminal);
			QList <Conductor *> other_conductors_list_t = terminal->conductors();

				//Get the other terminals of the parent element of @terminal, who share the same potential
				//This is use for element type "folio report", "terminal element" and "junction"
			for (Terminal *t : relatedPotentialTerminal(terminal, all_diagram,
								ignore_function_separation,
								stop_at_report_links))
			{
				if (!t_list->contains(t))
				{
					t_list -> append(t);
					other_conductors_list_t += t->conductors();
				}
			}

			other_conductors_list_t.removeAll(this);
			other_conductors_list_t.removeIf([](const Conductor *c) {
				return c->medium() != TerminalData::Electrical;
			});
				//Get the conductors at the same potential for each conductors of other_conductors_list_t
			for (Conductor *c : other_conductors_list_t) {
				other_conductors += c->relatedPotentialConductors(all_diagram, t_list,
								  ignore_function_separation,
								  stop_at_report_links);
			}

			other_conductors += QSet<Conductor*>(other_conductors_list_t.begin(),other_conductors_list_t.end());
		}
	}

	other_conductors.remove(this);

	if (declar_t_list) delete t_list;
	return(other_conductors);
}

/**
	@brief Conductor::functionSeparatedConductors
	Return the conductors that belong to this conductor's potential only
	by crossing a function separated terminal element -- a terminal
	element whose function separation checkbox (element information
	potential_isolating) is enabled, the checkbox the user ticks to stop
	sharing a terminal's properties with the other side of the terminal.

	Those conductors are deliberately not part of
	relatedPotentialConductors(): no property may be copied over them
	by default. Only what the node itself describes crosses that
	separation: the voltage / protocol and the drawing of the wire --
	colour, line style and width (@see
	ConductorProperties::applyNodePropertiesChange). Callers that push
	those fields over the whole potential use this method to reach the
	other side.

	It is simply the potential computed with the separations ignored,
	minus the potential that respects them.
	@param all_diagram : if true search in all diagram of the project,
	false search only in the parent diagram of this conductor
	@return a QSet of conductor, this conductor excluded
*/
QSet<Conductor *> Conductor::functionSeparatedConductors(const bool all_diagram)
{
	QSet<Conductor *> separated = relatedPotentialConductors(all_diagram, nullptr, true);
	separated.subtract(relatedPotentialConductors(all_diagram));
	separated.remove(this);

	return separated;
}

/**
	@brief Conductor::applySeparatedNodeProperties
	Copy into @p properties the fields a function separated terminal
	element lets through, taken from the conductors the other side of
	the separation holds (@see functionSeparatedConductors): the voltage
	/ protocol and the drawing of the wire, as if the terminal had no
	function separation. A field those conductors do not agree on is
	left as it is in @p properties.

	A new conductor applies this when its own side of the separation
	holds no wire to take anything from: what its own side says wins
	over the other side, however far that side reaches, and only the
	fields this side leaves empty come from across the separation.
	@sa ConductorProperties::applyAgreedNodeProperties
*/
void Conductor::applySeparatedNodeProperties(ConductorProperties &properties)
{
	QList<ConductorProperties> separated;
	for (Conductor *c : functionSeparatedConductors()) {
		separated << c->properties();
	}
		//And over a bridge, the way a function separation lets the node
		//through: the voltage and the drawing of the wire describe the
		//node the bridge joins, so a wire drawn onto that node takes
		//them however the terminals it lands on are built. Only where
		//the project has bridges join the circuit: without the box a
		//bridge is documentation only and gives nothing to anybody.
		//What the wires behind the bridge do not agree on is nobody's
		//to give. A wire being created stands on no folio yet, so the
		//project is asked for at the terminals it ends on
	QETProject *project = nullptr;
	for (Terminal *end : {terminal1, terminal2}) {
		Element *holder = end ? end->parentElement() : nullptr;
		if (holder && holder->diagram()) {
			project = holder->diagram()->project();
			break;
		}
	}
	if (project && project->bridgesJoinPotential()) {
		const auto bridged =
				BridgeManager::conductorsOverBridges(project, {this});
		for (Conductor *c : bridged) {
			separated << c->properties();
		}
	}
	properties.applyAgreedNodeProperties(separated);
}

/**
	@brief Conductor::applySeparatedNodePropertiesIfEmpty
	The rule for a wire being created, in one call: what a function
	separated terminal element lets through is taken from the other side
	of the separation (@see applySeparatedNodeProperties), but only when
	this wire's own side holds no wire to take anything from: what its
	own side says wins over the other side, however far that side
	reaches.

	Only wires being created are meant: a pasted wire keeping the
	properties it was copied with, or a wire being renumbered or split,
	has something of its own and is left alone. That is why this is not
	part of ConductorAutoNumerotation::numerate(), which runs on such
	wires too.

	A caller creating several wires in one gesture that join one
	potential (ConductorCreator) calls applySeparatedNodeProperties()
	with its own idea of "nothing of its own" instead: the wires of the
	gesture would see each other here.
*/
void Conductor::applySeparatedNodePropertiesIfEmpty()
{
	if (!relatedPotentialConductors().isEmpty()) {
		return;
	}
	ConductorProperties properties = this->properties();
	applySeparatedNodeProperties(properties);
	if (properties != this->properties()) {
		setProperties(properties);
	}
}

/**
	@brief Conductor::applyNextPotentialType
	Give this wire the potential type chosen on the toolbar for the next
	wires (@see QETProject::applyNextPotentialType). A wire that joins a
	potential takes what that potential has instead, so this does nothing
	when there is one.

	Only wires being created are meant, before they are numbered: the
	pieces of a wire that is split, or a wire made anew in place of
	another, are not new to the user and keep what they had.
*/
void Conductor::applyNextPotentialType()
{
	Diagram *folio = terminal1->diagram();
	if (medium() != TerminalData::Electrical || !folio || !folio->project()
			|| !relatedPotentialConductors().isEmpty()) {
		return;
	}
	ConductorProperties properties = this->properties();
	if (folio->project()->applyNextPotentialType(properties)) {
		setProperties(properties);
	}
}

/**
	@brief Conductor::diagramEditor
	@return The parent diagram editor or nullptr;
*/
QETDiagramEditor* Conductor::diagramEditor() const
{
	if (!diagram())                     return nullptr;
	if (diagram() -> views().isEmpty()) return nullptr;

	QWidget *w = const_cast<QGraphicsView *>(diagram() -> views().at(0));
	while (w -> parentWidget() && !w -> isWindow()) {
		w = w -> parentWidget();
	}
	return(qobject_cast<QETDiagramEditor *>(w));
}

/**
	@brief Conductor::editProperty
*/
void Conductor::editProperty()
{
	ConductorPropertiesDialog::PropertiesDialog(this, diagramEditor());
}

void Conductor::setSequenceNum(const autonum::sequentialNumbers& sn)
{
	replaceSequenceNum(sn);
	refreshText();
}

void Conductor::replaceSequenceNum(const autonum::sequentialNumbers& sn)
{
	m_autoNum_seq = sn;
	storeSequence();
}

/**
	@brief Conductor::storeSequence
	Write this wire's sequential numbers to its project's store, once it
	is placed.
*/
void Conductor::storeSequence()
{
	Diagram *d = diagram();
	QETProject *project = d ? d->project() : nullptr;
	projectDataBase *store = project ? project->dataBase() : nullptr;
	if (store && store->hasConductorProperties(m_uuid) && store->placedConductorCount(m_uuid) == 1)
		store->storeSequence(m_uuid, m_autoNum_seq);
}

/**
	@brief Conductor::setUpConnectionForFormula
	setup connection according to the variable of formula
	@param old_formula
	@param new_formula
*/
void Conductor::setUpConnectionForFormula(QString old_formula, QString new_formula)
{
	Diagram *diagram_ {diagram()};
	if (!diagram_) {
		diagram_ = terminal1->diagram();
	}
	if (diagram_)
	{
			//Because the variable %F is a reference to another text which can contain variables,
			//we must replace %F by the real text, to check if the real text contains the variable %id
		if (old_formula.contains("%F"))
			old_formula.replace("%F", diagram_->border_and_titleblock.folio());

		if (old_formula.contains("%id"))
			disconnect(diagram_->project(), &QETProject::projectDiagramsOrderChanged, this, &Conductor::refreshText);

			//Label is frozen, so we don't update it.
		if (m_freeze_label == true)
			return;

		if (new_formula.contains("%F"))
			new_formula.replace("%F", diagram_->border_and_titleblock.folio());

		if (new_formula.contains("%id"))
			connect(diagram_->project(), &QETProject::projectDiagramsOrderChanged, this, &Conductor::refreshText);
	}
}

/**
	@param a point
	@param b point
	@param c point
	@return true si le point a est contenu dans le rectangle delimite par les points b et c
*/
bool isContained(const QPointF &a, const QPointF &b, const QPointF &c) {
	return(
		isBetween(a.x(), b.x(), c.x()) &&
		isBetween(a.y(), b.y(), c.y())
	);
}

/**
	@brief Conductor::drawnColor
	@return the colour the conductor is drawn in: its potential type's when
	the project draws from them, its core's when it is a core of a cable
	drawn in its core colour (drawsCoreColors()), else its own
*/
QColor Conductor::drawnColor() const
{
	PotentialType type;
	if (potentialTypeFormat(&type)) return type.color;
	if (const auto *core = drawnCoreColor(m_properties)) return core->color;
	return m_properties.color;
}

/**
	@brief Conductor::drawnWidth
	@return the width in px the conductor is drawn at (without the extra
	width of a hover): its potential type's when the project draws from
	them and the conductor has one (potentialTypeFormat()), else its own
	cond_size. paint() takes the same.
*/
qreal Conductor::drawnWidth() const
{
	PotentialType type;
	return potentialTypeFormat(&type) ? type.width : m_properties.cond_size;
}

/**
	@brief Conductor::potentialTypeFormat
	The format the project gives the potential of this conductor.
	@param type : receives the type when there is one
	@return true when the project draws its conductors from potential
	types, and this conductor's type is one of them: its own, or, in the
	mode that takes types from where the potential starts and when it has
	none of its own, the one its potential takes from a source terminal.
	False leaves the conductor drawn from its own stored style.
*/
bool Conductor::potentialTypeFormat(PotentialType *type) const
{
		//A pipe or a signal line has no potential, so no potential type
	if (m_properties.m_medium != TerminalData::Electrical)
		return false;
	const Diagram *parent_diagram = diagram();
	QETProject *project = parent_diagram ? parent_diagram->project() : nullptr;
	if (!project || !project->potentialTypes().isEnabled())
		return false;
	if (!m_properties.m_potential_type.isEmpty())
		return project->potentialTypes().find(m_properties.m_potential_type, type);
	if (project->potentialTypes().mode() != PotentialTypes::Mode::AtSource)
		return false;
	return project->potentialTypes().find(project->derivedPotentialType(uuid()), type);
}

/**
	@brief Conductor::paintedPath
	@return the path drawn for this conductor: path(), with a hop at each
	place it crosses another conductor when the project draws hops
	(issue #436, QETProject::wireHops()). Cached until a conductor changes
	shape, moves, or enters or leaves a folio, so a repaint costs nothing.
	A moved conductor still repaints the hops of the others: a crossing
	lies inside the bounding rect of both conductors, which Qt repaints
	when either moves.
*/
QPainterPath Conductor::paintedPath() const
{
	const Diagram *parent_diagram = diagram();
	if (!parent_diagram || !parent_diagram->project()) {
		return path();
	}
	const WireHops::Mode mode = parent_diagram->project()->wireHops();
	if (mode == WireHops::Mode::None) {
		return path();
	}
	if (m_hops_generation == s_conductor_geometry_generation
		&& m_hops_mode == int(mode)) {
		return m_hops_path;
	}

	if (s_hop_candidates_diagram != parent_diagram
		|| s_hop_candidates_generation != s_conductor_geometry_generation)
	{
		s_hop_candidates.clear();
		const QList<Conductor *> conductors = parent_diagram->conductors();
		for (const Conductor *conductor : conductors)
		{
			HopCandidate candidate;
			candidate.conductor = conductor;
			candidate.rect = conductor->mapRectToScene(conductor->path().boundingRect());
			for (const QPointF &point : conductor->segmentsToPoints()) {
				candidate.points.append(conductor->mapToScene(point));
			}
			s_hop_candidates.append(candidate);
		}
		s_hop_candidates_diagram = parent_diagram;
		s_hop_candidates_generation = s_conductor_geometry_generation;
	}

	m_hops_path = path();
	m_hops_generation = s_conductor_geometry_generation;
	m_hops_mode = int(mode);

	const QList<QPointF> points = segmentsToPoints();
	if (points.size() < 2) {
		return m_hops_path;
	}
	QVector<QPointF> wire;
	for (const QPointF &point : points) {
		wire.append(mapToScene(point));
	}

		//A conductor crossing this one has path bounds overlapping its own;
		//adjusted by 1 because a straight conductor's bounds have no width
	const QRectF rect = mapRectToScene(path().boundingRect()).adjusted(-1, -1, 1, 1);
	QList<QVector<QPointF>> others;
	for (const HopCandidate &candidate : std::as_const(s_hop_candidates))
	{
		if (candidate.conductor != this
			&& rect.intersects(candidate.rect.adjusted(-1, -1, 1, 1))) {
			others.append(candidate.points);
		}
	}

	const QList<QPointF> scene_hops = WireHops::crossings(wire, others, mode);
	if (!scene_hops.isEmpty())
	{
		QList<QPointF> hops;
		for (const QPointF &hop : scene_hops) {
			hops.append(mapFromScene(hop));
		}
		m_hops_path = WireHops::path(QVector<QPointF>(points.begin(), points.end()), hops, mode);
	}
	return m_hops_path;
}

/**
	@return true if \a scene_point, where this conductor bends with
	\a bend_type, lies on one of the segments of \a c and \a c does not
	bend the same way at the same point.
*/
bool Conductor::bendMakesJunction(const Conductor *c, const QPointF &scene_point,
								  Qt::Corner bend_type) const
{
		// exprime le point dans les coordonnees de l'autre conducteur
	const QPointF conductor_point = c -> mapFromScene(scene_point);
	bool on_conductor = false;
	for (ConductorSegment *segment : c -> segmentsList())
	{
		if (isContained(conductor_point, segment -> firstPoint(), segment -> secondPoint()))
		{
			on_conductor = true;
			break;
		}
	}
	if (!on_conductor)
		return false;

		// ce point commun ne doit pas etre une bifurcation identique a celle-ci
	for (const ConductorBend &cb : c -> bends())
	{
		if (cb.first == conductor_point && cb.second == bend_type)
			return false;
	}
	return true;
}

/**
	@return the positions, in this conductor's coordinates, of the junction
	dots this conductor draws: each of its bends that lies on another
	conductor of the same potential, unless that conductor bends the same
	way at the same point.
*/
QList<QPointF> Conductor::junctions() const
{
	QList<QPointF> junctions_list;

	QList<ConductorBend> bends_list = bends();
	if (bends_list.isEmpty()) {
		return(junctions_list);
	}

		// Every conductor of the potential on this folio, not only those on
		// this conductor's own terminals: a bend can lie on a conductor it
		// shares no terminal with, e.g. when the horizontal parts of a chain
		// of conductors are dragged over each other (issue #1280).
	const QList<Conductor *> other_conductors =
			const_cast<Conductor *>(this)->relatedPotentialConductors(false).values();
	if (other_conductors.isEmpty()) {
		return(junctions_list);
	}

	QList<QPointF> points = segmentsToPoints();
	for (int i = 1 ; i < (points.size() -1) ; ++ i) {
		QPointF point = points.at(i);

		// determine si le point est une bifurcation ou non
		bool is_bend = false;
		Qt::Corner current_bend_type = Qt::TopLeftCorner;
		foreach(ConductorBend cb, bends_list)
		{
			if (cb.first == point)
			{
				is_bend = true;
				current_bend_type = cb.second;
				break;
			}
		}
		// si le point n'est pas une bifurcation, il ne peut etre une jonction (enfin pas au niveau de ce conducteur)
		if (!is_bend) continue;

		QPointF scene_point = mapToScene(point);

		bool is_junction = false;
		for (Conductor *c : other_conductors)
		{
			if (bendMakesJunction(c, scene_point, current_bend_type))
			{
				is_junction = true;
				break;
			}
		}
		if (is_junction) junctions_list << point;
	}
	return(junctions_list);
}

/**
	@return la liste des bifurcations de ce conducteur ; ConductorBend est un
	typedef pour une QPair\<QPointF, Qt::Corner\>. Le point indique la position
	(en coordonnees locales) de la bifurcation tandis que le Corner indique le
	type de bifurcation.
*/
QList<ConductorBend> Conductor::bends() const
{
	QList<ConductorBend> points;
	if (!segments) return(points);

	// recupere la liste des segments de taille non nulle
	QList<ConductorSegment *> visible_segments;
	ConductorSegment *segment = segments;
	while (segment -> hasNextSegment()) {
		if (!segment -> isPoint()) visible_segments << segment;
		segment = segment -> nextSegment();
	}
	if (!segment  -> isPoint()) visible_segments << segment;

	ConductorSegment *next_segment;
	for (int i = 0 ; i < visible_segments.count() -1 ; ++ i) {
		segment = visible_segments[i];
		next_segment = visible_segments[i + 1];
		if (!segment -> isPoint() && !next_segment -> isPoint()) {
			// si les deux segments ne sont pas dans le meme sens, on a une bifurcation
			if (next_segment -> type() != segment -> type()) {
				Qt::Corner bend_type;
				qreal sl = segment -> length();
				qreal nsl = next_segment -> length();

				if (segment -> isHorizontal()) {
					if (sl < 0 && nsl < 0) {
						bend_type = Qt::BottomLeftCorner;
					} else if (sl < 0 && nsl > 0) {
						bend_type = Qt::TopLeftCorner;
					} else if (sl > 0 && nsl < 0) {
						bend_type = Qt::BottomRightCorner;
					} else {
						bend_type = Qt::TopRightCorner;
					}
				} else {
					if (sl < 0 && nsl < 0) {
						bend_type = Qt::TopRightCorner;
					} else if (sl < 0 && nsl > 0) {
						bend_type = Qt::TopLeftCorner;
					} else if (sl > 0 && nsl < 0) {
						bend_type = Qt::BottomRightCorner;
					} else {
						bend_type = Qt::BottomLeftCorner;
					}
				}
				points << qMakePair(segment -> secondPoint(), bend_type);
			}
		}
	}
	return(points);
}

/**
	@param start Point de depart
	@param end Point d'arrivee
	@return le coin vers lequel se dirige le trajet de start vers end
*/
Qt::Corner Conductor::movementType(const QPointF &start, const QPointF &end) {
	Qt::Corner result = Qt::BottomRightCorner;
	if (start.x() <= end.x()) {
		result = start.y() <= end.y() ? Qt::BottomRightCorner : Qt::TopRightCorner;
	} else {
		result = start.y() <= end.y() ? Qt::BottomLeftCorner : Qt::TopLeftCorner;
	}
	return(result);
}

/// @return le type de trajet actuel de ce conducteur
Qt::Corner Conductor::currentPathType() const
{
	return(movementType(terminal1 -> dockConductor(), terminal2 -> dockConductor()));
}

/// @return les profils de ce conducteur
ConductorProfilesGroup Conductor::profiles() const
{
	return(conductor_profiles);
}

/**
	@brief Conductor::setProfiles
	@param cpg : the new profils of conductor
*/
void Conductor::setProfiles(const ConductorProfilesGroup &cpg) {
	conductor_profiles = cpg;
		//Not on a folio yet, it does not know whether it keeps them
	m_profiles_waiting = !diagram();
	if (keepsRoute()) {
		applyKeptRoute();
		return;
	}
	if (conductor_profiles[currentPathType()].isNull()) {
		generateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
		modified_path = hasShape(conductor_profiles);
		storePath();
	} else {
		updateConductorPath(terminal1 -> dockConductor(), terminal1 -> orientation(), terminal2 -> dockConductor(), terminal2 -> orientation());
		modified_path = true;
		storePath();
	}
	if (properties().type == ConductorProperties::Multi) {
		calculateTextItemPosition();
	}
}

/// Supprime les segments
void Conductor::deleteSegments()
{
	if (segments != nullptr) {
		while (segments -> hasNextSegment()) delete segments -> nextSegment();
		delete segments;
		segments = nullptr;
	}
}

/**
 * @brief Conductor::movePointIntoPolygon
 * @param point : A point located outside the polygon
 * @param polygon : The polygon in which we want to move the point
 * @return the position of the point, once brought back into the polygon,
 * or more exactly on the edge of the polygon
 */
QPointF Conductor::movePointIntoPolygon(const QPointF &point, const QPainterPath &polygon)
{
		// decomposes the polygon into lines and points
	const QList<QPolygonF> polygons = polygon.simplified().toSubpathPolygons();
	QList<QLineF> lines;
	QList<QPointF> points;

	for (QPolygonF polygon : polygons)
	{
		if (polygon.count() <= 1)
			continue;

			// lines and points are counted
		for (int i = 1 ; i < polygon.count() ; ++ i) {
			lines << QLineF(polygon.at(i - 1), polygon.at(i));
			points << polygon.at(i -1);
		}
	}

		// we make orthogonal projections of the point on the different
		// segments of the polygon, sorting them by increasing length
	QMap<qreal, QPointF> intersections;
	for (QLineF line : lines)
	{
		QPointF intersection_point;
		if (QET::orthogonalProjection(point, line, &intersection_point)) {
			intersections.insert(QLineF(intersection_point, point).length(), intersection_point);
		}
	}

	if (intersections.count())
	{
			// the shortest length for an orthogonal project is determined
		QPointF the_point = intersections[intersections.keys().first()];
		return(the_point);
	}
	else
	{
			// determines the corner of the polygon closest to the outer point
		qreal minimum_length = -1;
		int point_index = -1;
		for (int i = 0 ; i < points.count() ; ++ i)
		{
			qreal length = qAbs(QLineF(points.at(i), point).length());
			if (minimum_length < 0 || length < minimum_length) {
				minimum_length = length;
				point_index    = i;
			}
		}
			// we now know the closest corner of the text


		if (point_index == -1 ||
			point_index+1 > points.size()) {
			return QPointF(0,0);
		}

			// no orthogonal projection gave anything, we put the text on one of the corners of the polygon
		return(points.at(point_index));
	}
}

namespace {
	/// The two ends of @p conductor on the folio, smaller first, compared
	/// by x then y.
	QPair<QPointF, QPointF> conductorEnds(const Conductor *conductor)
	{
		auto less = [](const QPointF &a, const QPointF &b) {
			return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
		};
		QPointF a = conductor->terminal1 ? conductor->terminal1->dockConductor() : QPointF();
		QPointF b = conductor->terminal2 ? conductor->terminal2->dockConductor() : QPointF();
		if (less(b, a))
			std::swap(a, b);
		return qMakePair(a, b);
	}

	/// True if @p a comes before @p b in an order that is the same in every
	/// run: by where the conductor's ends are on the folio, then by uuid.
	/// Not by uuid first: a project generated again by a script gets new
	/// uuids each time, and a file with no conductor uuids gets new ones on
	/// every load, while the drawing is the same.
	bool stableConductorLess(const Conductor *a, const Conductor *b)
	{
		const auto ea = conductorEnds(a), eb = conductorEnds(b);
		const qreal ka[4] = {ea.first.x(), ea.first.y(), ea.second.x(), ea.second.y()};
		const qreal kb[4] = {eb.first.x(), eb.first.y(), eb.second.x(), eb.second.y()};
		for (int i = 0; i < 4; ++i)
			if (ka[i] != kb[i])
				return ka[i] < kb[i];
		return a->uuid() < b->uuid();
	}
}

/**
	@brief longestConductorInPotential
	@param conductor : a conductor in the potential to search
	@param all_diagram : true -> search in the whole project, false -> search only in the diagram of conductor
	@return the longest conductor in the same potential of conductor
*/
Conductor * longestConductorInPotential(Conductor *conductor, bool all_diagram) {
	Conductor *longest_conductor = conductor;
	qreal longest_length = conductor->length();
	//Search the longest conductor.
	//Conductors of equal length are common (a symmetrical layout), and the
	//set is iterated in pointer order, which changes from run to run: so a
	//tie is broken by an order that does not, or the potential's text lands
	//on a different conductor each time the same file is opened or exported.
	foreach (Conductor *c, conductor -> relatedPotentialConductors(all_diagram))
	{
		const qreal length = c->length();
		if (qAbs(length - longest_length) < 1e-6) {
			if (stableConductorLess(c, longest_conductor))
				longest_conductor = c;
		}
		else if (length > longest_length) {
			longest_conductor = c;
			longest_length = length;
		}
	}

	return longest_conductor;
}

/**
	@brief relatedConductors
	@param conductor
	@return return all conductors who share the same terminals
	of conductor given as parameter,
	except conductor itself.
*/
QList <Conductor *> relatedConductors(const Conductor *conductor) {
	QList<Conductor *> other_conductors_list = conductor -> terminal1 -> conductors();
	other_conductors_list << conductor -> terminal2->conductors();
	other_conductors_list.removeAll(const_cast<Conductor *> (conductor));
	return(other_conductors_list);
}

/**
	@brief Conductor::setFreezeLabel
	Freeze this conductor label if true
	Unfreeze this conductor label if false
	@param freeze
*/
void Conductor::setFreezeLabel(bool freeze)
{
	m_freeze_label = freeze;
	storeLayout();

	if (m_freeze_label != freeze)
	{
		m_freeze_label = freeze;
		QString f = m_properties.m_formula;
		setUpConnectionForFormula(f,f);
	}
}

/**
	@brief Conductor::setAutomatic
	An automatic wire is laid by AutoConnect, not placed: it cannot be
	selected, so a click or a selection rectangle catches only what the
	user placed.
	@param automatic
*/
void Conductor::setAutomatic(bool automatic)
{
	m_automatic = automatic;
	setFlag(QGraphicsItem::ItemIsSelectable, !automatic);
	if (automatic) {
		setSelected(false);
	}
	updateTextVisibility();
}
