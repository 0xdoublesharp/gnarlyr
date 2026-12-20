"""Shared readers for the firmware, release and site tools."""
import json
import re


def parse_players_config(source, global_name):
    match = re.search(r"\bglobalThis\." + re.escape(global_name) + r"\s*=\s*(\{.*\})\s*;\s*$",
                      source.decode(), re.S)
    if not match:
        raise ValueError(f"players-config.js must assign a JSON object to globalThis.{global_name}")
    return release_aliases(json.loads(match[1]))


TRACK_CHANNELS = {"stable", "alpha", "beta", "rc"}
TRACK_LABELS = {"Stable", "Preview"}
UPCOMING_LABELS = {"Early Preview", "Source build"}


def check_tracks(config):
    """Reject a track model that the site could not label or resolve."""
    tracks = config.get("tracks")
    if tracks is None:
        return
    if not isinstance(tracks, dict) or not tracks:
        raise ValueError("players-config.js: tracks must name at least one version line")
    for track_id, track in tracks.items():
        where = f"players-config.js: track {track_id}"
        if not re.fullmatch(r"[1-9][0-9]*\.(?:0|[1-9][0-9]*)", track_id):
            raise ValueError(f"{where} must be a version line such as 1.0")
        if track.get("channel") not in TRACK_CHANNELS:
            raise ValueError(f"{where} needs a channel: {', '.join(sorted(TRACK_CHANNELS))}")
        if track.get("label") != ("Stable" if track["channel"] == "stable" else "Preview"):
            raise ValueError(f"{where} label must be Stable for stable tracks and Preview otherwise")
        abi = track.get("addonAbi", False)
        if abi is not None and (type(abi) is not int or abi < 1):
            raise ValueError(f"{where} addonAbi must be null or a positive integer")
        issues = track.get("knownIssues", False)
        if issues is not None and not (isinstance(issues, str) and issues.startswith("https://")):
            raise ValueError(f"{where} knownIssues must be null or an https URL")
        if not isinstance(track.get("highlights", ""), str):
            raise ValueError(f"{where} highlights must be a short phrase")
        upcoming = track.get("upcoming")
        if upcoming is not None:
            if track["channel"] == "stable":
                raise ValueError(f"{where} is stable, so it cannot announce an upcoming preview")
            if upcoming.get("label") not in UPCOMING_LABELS or not upcoming.get("summary") \
                    or not re.fullmatch(re.escape(track_id) + r"\.[0-9]+(?:-[0-9A-Za-z.]+)?",
                                        upcoming.get("targetVersion", "")):
                raise ValueError(f"{where} upcoming needs a label, a summary and a {track_id} targetVersion")
    players = {}
    for player in config.get("players", []):
        where = f"players-config.js: player {player.get('id')}"
        listed = player.get("tracks")
        if not listed or len(set(listed)) != len(listed) or not set(listed) <= tracks.keys():
            raise ValueError(f"{where} must list known tracks once each")
        if player.get("defaultTrack") not in listed:
            raise ValueError(f"{where} defaultTrack must be one of its tracks")
        players[player["id"]] = listed
    for target_id, target in config.get("targets", {}).items():
        listed = players.get(target.get("player"))
        keyed = [key for key in target.get("releases", {}) if key not in ("stable", "prerelease")]
        if listed is None or keyed != [track for track in tracks if track in listed]:
            raise ValueError(f"players-config.js: target {target_id} releases must name its player's tracks in order")
        for track_id in keyed:
            pin = target["releases"][track_id]
            if pin is not None and not re.fullmatch(r"v" + re.escape(track_id) + r"\.[0-9]+(?:-[0-9A-Za-z.]+)?",
                                                    str(pin.get("tag"))):
                raise ValueError(f"players-config.js: target {target_id} {track_id} pin needs a {track_id} tag")


def release_aliases(config):
    """Derive releaseTrack, releases.stable/prerelease and upcoming from the track model.

    site.js mirrors this. Fields that are already present win, so older configs and
    previews that set them keep working, and running this twice changes nothing.
    """
    check_tracks(config)
    tracks = config.get("tracks") or {}
    for player in config.get("players", []):
        track = tracks.get(player.get("defaultTrack"))
        if track and "releaseTrack" not in player:
            player["releaseTrack"] = track["channel"]
    for target in config.get("targets", {}).values():
        releases = target.setdefault("releases", {})
        keyed = [track_id for track_id in tracks if track_id in releases]
        if not keyed:
            continue

        def latest(stable):
            return next((releases[track_id] for track_id in reversed(keyed)
                         if (tracks[track_id]["channel"] == "stable") == stable and releases[track_id]), None)

        releases.setdefault("stable", latest(True))
        releases.setdefault("prerelease", latest(False))
        if "upcoming" not in target:
            track_id = next((track_id for track_id in reversed(keyed) if tracks[track_id].get("upcoming")), None)
            if track_id:
                target["upcoming"] = {**tracks[track_id]["upcoming"], "channel": tracks[track_id]["channel"]}
    return config


def setting_titles(entries):
    """Read the original positional and newer designated menu initializers."""
    return re.findall(r"\{\s*(?:\.title\s*=\s*)?(STR_[A-Z0-9_]+)\s*,", entries)


def _track_of(tag):
    match = re.fullmatch(r"v([0-9]+)\.([0-9]+)\.[0-9]+(?:-[0-9A-Za-z.-]+)?", str(tag))
    return f"{match[1]}.{match[2]}" if match else None


def has_release(config, scope="*", track=None):
    """Whether players-config.js pins a download for a target, a player's targets, or any target ("*"),
    optionally on one track. site.js hasRelease asks the same of the live GitHub releases."""
    players = {player["id"]: player for player in config["players"]}
    targets = list(config["targets"]) if scope == "*" else players[scope]["targets"] if scope in players else [scope]
    for target_id in targets:
        target = config["targets"][target_id]
        if target.get("hardwareDownloads") is False:
            continue
        for pin in target.get("releases", {}).values():
            if pin and (track is None or _track_of(pin.get("tag")) == track):
                return True
    return False


def stock_install_state(target):
    """How the site describes a first install from stock firmware, from the target's flags:
    verified, alpha (an unverified Early Preview step) or none."""
    if target.get("stockInstallVerified"):
        return "verified"
    return "alpha" if target.get("stockInstallAlpha") else "none"
