"""Contents of the scenery library for the scenarios "procedures" and "flight" """
import math

EARTH_NM = 6371 / 1.852


def end_point(lonx: float, laty: float, distance: float, course: float) -> tuple:
    d, lat, c = distance / EARTH_NM, math.radians(laty), math.radians(course)
    lat2 = math.asin(math.sin(lat) * math.cos(d) + math.cos(lat) * math.sin(d) * math.cos(c))
    lon2 = math.radians(lonx) + math.atan2(math.sin(c) * math.sin(d) * math.cos(lat), math.cos(d) - math.sin(lat) * math.sin(lat2))
    return math.degrees(lon2), math.degrees(lat2)


# Fixes of procedures at EDDM
FIXES = {
    # STAR
    "MSTTT": (10.4, 48.9), "MSTAA": (10.8, 48.7), "MSTBB": (11.0, 48.6), "MSTCC": (11.1, 48.5),
    # Approach
    "MIAFA": (11.2, 48.5), "MCFAA": (11.4, 48.35), "MFAFA": (11.55, 48.35), "MISAA": (12.1, 48.35),
    # Leg types
    "LEGAA": (11.0, 48.0), "LEGBB": (11.3, 48.0), "LEGDD": (11.3, 48.4),
    "ARCAA": end_point(11.0, 48.05, 5, 0), "ARCBB": end_point(11.0, 48.05, 5, 90),
}

LVO = dict(recommended_fix_type="V", recommended_fix_ident="LVO", recommended_fix_region="ED", recommended_fix_lonx=11.0,
           recommended_fix_laty=48.05)

# Name of approach, first fix and leg which is tested in "legTypes" of proceduretest.cpp
LEG_TYPES = [
    ("TF", "LEGAA", dict(fix="LEGBB")),
    ("DF", "LEGAA", dict(fix="LEGBB")),
    ("CF", "LEGAA", dict(fix="LEGBB", course=90, distance=12)),
    ("CFINT", "LEGAA", dict(type="CF", fix="LEGDD", course=0, distance=30)),
    ("FA", "LEGAA", dict(fix="LEGAA", course=90, altitude1=5000, alt_descriptor="+")),
    ("CA", "LEGAA", dict(course=45, altitude1=5000, alt_descriptor="+")),
    ("VA", "LEGAA", dict(course=45, altitude1=5000, alt_descriptor="+")),
    ("FC", "LEGAA", dict(fix="LEGAA", course=45, distance=8)),
    ("FD", "LEGAA", dict(fix="LEGAA", course=90, distance=5, **LVO)),
    ("CD", "LEGAA", dict(course=90, distance=5, **LVO)),
    ("VD", "LEGAA", dict(course=90, distance=5, **LVO)),
    ("CR", "LEGAA", dict(course=90, theta=135, **LVO)),
    ("VR", "LEGAA", dict(course=90, theta=135, **LVO)),
    ("AFR", "ARCAA", dict(type="AF", fix="ARCBB", turn_direction="R", rho=5, theta=90, **LVO)),
    ("AFL", "ARCAA", dict(type="AF", fix="ARCBB", turn_direction="L", rho=5, theta=90, **LVO)),
    ("RFR", "ARCAA", dict(type="RF", fix="ARCBB", turn_direction="R", **LVO)),
    ("PIL", "LEGAA", dict(type="PI", fix="LEGAA", turn_direction="L", course=90, distance=10)),
    ("PIR", "LEGAA", dict(type="PI", fix="LEGAA", turn_direction="R", course=90, distance=10)),
    ("HM", "LEGAA", dict(fix="LEGAA", turn_direction="R", course=90, time=1)),
    ("HA", "LEGAA", dict(fix="LEGAA", turn_direction="L", course=90, distance=6, altitude1=5000, alt_descriptor="+")),
    ("HF", "LEGAA", dict(fix="LEGAA", turn_direction="R", course=90, distance=4)),
    ("FM", "LEGAA", dict(fix="LEGAA", course=90)),
    ("VM", "LEGAA", dict(course=90)),
]


def add_procedure_data(insert, db, atools):
    """Procedures of all kinds at EDDM (airport 4, runway ends 7 and 8)"""
    leg_id = [100]

    def add_legs(table: str, parent: int, legs: list, missed: int = None):
        for leg in legs:
            leg_id[0] += 1
            values = dict(is_flyover=0, is_true_course=0)
            values.update(leg)
            fix = values.pop("fix", None)
            if fix == "RW09":
                values.update(fix_type="R", fix_ident="RW09", fix_airport_ident="EDDM", fix_lonx=11.77, fix_laty=48.35)
            elif fix is not None:
                values.update(fix_type="W", fix_ident=fix, fix_region="ED", fix_lonx=FIXES[fix][0], fix_laty=FIXES[fix][1])
            if table == "approach":
                values["is_missed"] = values.pop("missed", 0)
            insert(db, f"{table}_leg", **{f"{table}_leg_id": leg_id[0], f"{table}_id": parent}, **values)

    def add_approach(number: int, name: str, legs: list, runway="09", arinc="", **values):
        ends = {"09": 7, "27": 8}
        insert(db, "approach", **dict(dict(approach_id=number, airport_id=4, runway_end_id=ends.get(runway), airport_ident="EDDM",
                                           runway_name=runway, arinc_name=arinc, has_gps_overlay=0, fix_type="W", fix_ident=name), **values))
        add_legs("approach", number, legs)

    def add_transition(number: int, approach: int, name: str, legs: list):
        insert(db, "transition", transition_id=number, approach_id=approach, type="F", fix_type="W", fix_ident=name, fix_region="ED")
        add_legs("transition", number, legs)

    for i, (ident, (lonx, laty)) in enumerate(FIXES.items(), 200):
        insert(db, "waypoint", waypoint_id=i, file_id=1, ident=ident, name=ident, region="ED", type="WN", num_victor_airway=0,
               num_jet_airway=0, mag_var=0, lonx=lonx, laty=laty)
    insert(db, "vor", vor_id=20, file_id=1, ident="LVO", name="Leg VOR", region="ED", type="H", frequency=113500, range=130,
           mag_var=0, dme_only=0, lonx=11.0, laty=48.05)

    # STAR for one runway and same for all runways
    star = [dict(type="IF", fix="MSTAA"), dict(type="TF", fix="MSTBB", altitude1=9000, altitude2=7000, alt_descriptor="B"),
            dict(type="TF", fix="MSTCC", altitude1=6000, alt_descriptor="+", speed_limit=210, speed_limit_type="-")]
    add_approach(100, "MSTA1A", star, type="GPS", suffix="A", has_gps_overlay=1, arinc="RW09")
    add_transition(100, 100, "MSTTT", [dict(type="IF", fix="MSTTT"), dict(type="TF", fix="MSTAA")])
    add_approach(101, "MSTA2A", star, runway=None, type="GPS", suffix="A", has_gps_overlay=1, arinc="ALL")

    # ILS with transition and missed approach
    ils = [dict(type="IF", fix="MCFAA", altitude1=4000, alt_descriptor="+", approach_fix_type="I"),
           dict(type="CF", fix="MFAFA", course=90, distance=6, altitude1=3000, alt_descriptor="A", approach_fix_type="F"),
           dict(type="CF", fix="RW09", course=90, distance=8.8, altitude1=1537, alt_descriptor="A", approach_fix_type="M", vertical_angle=-3)]
    missed = [dict(type="CA", missed=1, course=90, altitude1=3000, alt_descriptor="+"), dict(type="DF", missed=1, fix="MISAA"),
              dict(type="HM", missed=1, fix="MISAA", course=270, turn_direction="R", time=1, altitude1=5000, alt_descriptor="A")]
    add_approach(110, "MFAFA", ils + missed, type="ILS", suffix="Z", arinc="I09Z", has_vertical_angle=1)
    add_transition(110, 110, "MIAFA", [dict(type="IF", fix="MIAFA", approach_fix_type="A"), dict(type="TF", fix="MCFAA")])

    # SID for runway 27 of EDDM: Climb, heading to intercept a course
    add_approach(120, "MSID1D", [dict(type="CA", course=270, altitude1=2087, alt_descriptor="+"),
                                 dict(type="CF", fix="MCFAA", course=270, distance=10)],
                 runway="27", type="GPS", suffix="D", has_gps_overlay=1, arinc="RW27")

    # Restriction is above the normal climb path
    add_approach(121, "MSID2D", [dict(type="CA", course=270, altitude1=2087, alt_descriptor="+"),
                                 dict(type="CF", fix="MCFAA", course=270, distance=10, altitude1=12000, alt_descriptor="+")],
                 runway="27", type="GPS", suffix="D", has_gps_overlay=1, arinc="RW27")

    # Hold in transition and approach with matching vertical path
    add_transition(111, 110, "MSTCC", [dict(type="IF", fix="MSTCC"), dict(type="TF", fix="MIAFA"),
                                       dict(type="HF", fix="MIAFA", course=138, turn_direction="R", distance=4), dict(type="TF", fix="MCFAA")])
    add_approach(160, "VPATH", [dict(ils[0]), dict(ils[1], alt_descriptor="+"), dict(ils[2])], type="RNAV", suffix="P", arinc="R09P",
                 has_vertical_angle=1)

    # Transition and approach are connected by vectors
    add_approach(130, "VECTA", ils + missed, type="VOR", suffix="V", arinc="V09V")
    add_transition(130, 130, "MIAFA", [dict(type="IF", fix="MIAFA"), dict(type="FM", fix="MIAFA", course=180)])
    # Transitions which do not start with an initial fix
    add_transition(131, 130, "MSTCC", [dict(type="CF", fix="MSTCC", course=90, distance=10), dict(type="TF", fix="MCFAA")])
    add_approach(140, "MSTA3A", star, type="GPS", suffix="A", has_gps_overlay=1, arinc="RW09")
    add_transition(140, 140, "MSTTT", [dict(type="CF", fix="MSTTT", course=90, distance=10), dict(type="TF", fix="MSTAA")])

    # Missed approach continues with vectors to an initial fix
    add_approach(150, "MISSV", ils + [dict(type="CA", missed=1, course=90, altitude1=3000, alt_descriptor="+"),
                                      dict(type="IF", missed=1, fix="MISAA")], type="VOR", suffix="W", arinc="V09W")

    for i, (name, first, leg) in enumerate(LEG_TYPES, 200):
        add_approach(i, name, [dict(type="IF", fix=first), dict(dict(type=name), **leg)], type="RNAV")
    # Course to intercept another leg
    add_approach(250, "CI", [dict(type="IF", fix="LEGAA"), dict(type="CI", course=90), dict(type="CF", fix="LEGDD", course=0, distance=30)],
                 type="RNAV")

    db.execute("update airport set num_approach = 10 where airport_id = 4")
    db.executescript((atools / "resources/sql/fs/db/populate_nav_search.sql").read_text(encoding="utf-8"))
