#!/usr/bin/env bash
# Build and publish the QElectroTech Debian/Ubuntu packages
# (git source -> pbuilder stable/sid -> sign -> reprepro -> rsync, then Ubuntu PPA)
set -euo pipefail

#### Configuration ##############################################################
DEBEMAIL="scorpio@qelectrotech.org"
DEBFULLNAME="Laurent Trinques"
export DEBEMAIL DEBFULLNAME

DEFAULT_DIR="$HOME/paquet_qet"
SRC_DIR="$DEFAULT_DIR/qet_git"
APT_REPO="$HOME/apt"
PBUILDERRC="$HOME/.pbuilderrc"
CACHE=/var/cache/pbuilder
ARCH=amd64
MIN_FREE_GB=10                       # warn below this free space (GB) on the pbuilder disk

DEB_KEY=
PPA_KEY=
PPA_SERIES=(stonking resolute)      # séries Ubuntu ayant Qt6 + KF6 en paquets   # Ubuntu 26.04 LTS: first series with Qt6 + KF6 packages
PPA_NAME=my-ppa-dev
RSYNC_TARGET="server:download.qelectrotech.org/qet/builds/debian/"

# pbuilder distribution -> name of its directory in /var/cache/pbuilder
declare -A RESULT_DIR=( [stable]="stable-$ARCH" [sid]="unstable-$ARCH" )
DISTS=(stable sid)

#### Helpers ####################################################################
RED="\033[1;31m"; YEL="\033[1;33m"; BLU="\033[1;34m"; END="\033[m"

confirm() {                          # confirm "question" -> true only for y/Y (default: no)
    local a
    echo -en "${RED}$1 [y/N] ${END}"
    read -r a
    [[ $a == [Yy] ]]
}
info() { echo -e "${YEL}$*${END}"; }
step() { echo -e "${BLU}$*${END}"; }
die()  { echo -e "${RED}$*${END}" >&2; exit 1; }

# Needed for the gpg pinentry in a terminal (gpg-agent starts on demand)
GPG_TTY=$(tty) || true
export GPG_TTY

sudo -v                              # ask for the sudo password once

#### Source and version #########################################################
cd "$SRC_DIR" || die "Source directory not found: $SRC_DIR"
git submodule init
git submodule update
git pull --recurse-submodules

# Revision number shown in the package version (git commit count + offset)
REV=${REV:-$(( $(git rev-list HEAD --count) + 473 ))}

VERSION=$(sed -n 's/.*return QVersionNumber{\([^}]*\)}.*/\1/p' sources/qetversion.cpp \
          | head -n 1 | tr -d ' ' | tr ',' '.')
[[ -n $VERSION ]] || die "Cannot read the version from sources/qetversion.cpp"

NAME="qelectrotech-$VERSION.r$REV"
OUT="$DEFAULT_DIR/$REV"
step "Version $VERSION, revision $REV ($NAME)"

#### Free space check ###########################################################
free_gb=$(df -BG --output=avail "$CACHE" | tail -n 1 | tr -dc '0-9')
if (( free_gb < MIN_FREE_GB )); then
    echo -e "${RED}Only ${free_gb} GB free on the pbuilder disk (< ${MIN_FREE_GB} GB).${END}"
    confirm "Continue anyway?" || exit 1
fi

#### Clean pbuilder #############################################################
if confirm "Delete the previously built packages (qe*) in pbuilder result/ ?"; then
    for d in "${DISTS[@]}"; do
        sudo find "$CACHE/${RESULT_DIR[$d]}/result" -maxdepth 1 -type f -name 'qe*' -delete
    done
    info "Old built packages deleted."
else
    info "Built packages kept."
fi

if confirm "Clean the pbuilder apt cache and build directories?"; then
    for d in "${DISTS[@]}"; do
        # sudo resets the environment, so DIST/ARCH must follow sudo, and root
        # does not read your ~/.pbuilderrc, hence --configfile
        sudo DIST="$d" ARCH="$ARCH" pbuilder clean --configfile "$PBUILDERRC"
    done
else
    info "Apt cache kept."
fi

if confirm "Update all chroots?"; then
    for d in "${DISTS[@]}"; do
        sudo DIST="$d" pbuilder update --override-config --configfile "$PBUILDERRC"
    done
else
    info "Chroots not updated."
fi

#### Source tarball and debian/ #################################################
step "Preparing the source $NAME"
cd "$DEFAULT_DIR"
rm -rf "./$NAME" "./$NAME.tar.gz"

# Copy without any .git (also removes the .git files of the submodules)
rsync -a --exclude='.git' "$SRC_DIR/" "./$NAME/"
tar czf "$NAME.tar.gz" "$NAME/"

cd "$NAME"
dh_make -e scorpio@qelectrotech.org -c gpl2 -f "../$NAME.tar.gz"   # creates the orig tarball

# Take the debian/ folder of paquet_qet. It is merged over the dh_make one, as before.
# (To start from a clean folder instead, uncomment the next line.)
# rm -rf debian
cp -r "$DEFAULT_DIR/debian/." debian/
rm -rf debian/*.ex debian/*.EX debian/README*      # leftovers of dh_make

dch -d -D unstable "New upstream git version "
if confirm "Edit the changelog?"; then
    dch --edit
else
    info "Changelog not edited."
fi

#### Debian build ###############################################################
if confirm "Build the Debian packages?"; then
    step "Building (sid, then stable)"
    STAMP=$(mktemp)
    sudo DIST=sid ARCH="$ARCH" pdebuild --configfile "$PBUILDERRC"
    dch -i -D stable "Backport stable "
    sudo DIST=stable ARCH="$ARCH" pdebuild --configfile "$PBUILDERRC"
    step "Build finished."

    mkdir -p "$OUT/stable/$ARCH" "$OUT/sid/$ARCH"
    # only what was built just now (the -newer test avoids copying old packages)
    find "$CACHE/${RESULT_DIR[stable]}/result" -maxdepth 1 -type f -name 'qe*' -newer "$STAMP" \
        -exec cp -t "$OUT/stable/$ARCH" {} +
    find "$CACHE/${RESULT_DIR[sid]}/result" -maxdepth 1 -type f -name 'qe*' -newer "$STAMP" \
        -exec cp -t "$OUT/sid/$ARCH" {} +
    rm -f "$STAMP"
else
    info "No Debian build."
fi

#### Sign, publish ##############################################################
if confirm "Sign all packages in $OUT?"; then
    for d in stable sid; do
        ( cd "$OUT/$d/$ARCH" && debsign -k "$DEB_KEY" ./*.changes )
        info "All $d $ARCH packages are signed."
    done
else
    info "Packages not signed."
fi

if confirm "Add the packages to the reprepro repository ($APT_REPO)?"; then
    (
        cd "$APT_REPO"
        reprepro -vb . includedeb unstable "$OUT"/sid/"$ARCH"/*.deb
        reprepro -vb . includedeb stable   "$OUT"/stable/"$ARCH"/*.deb
        reprepro -b . export
    )
else
    info "reprepro skipped."
fi

if confirm "RSYNC the Debian repository to TF?"; then
    info "rsync to TF: ssh password/passphrase may be asked"
    for try in 1 2 3; do
        if rsync -e ssh -av -W --delete-after --no-owner --no-g --chmod=g+w --progress \
                 --exclude-from="$DEFAULT_DIR/script/ExclusionRSync" \
                 "$APT_REPO/" "$RSYNC_TARGET"; then
            break
        fi
        echo "RSYNC ERROR (try $try/3): problem syncing $NAME"
        (( try == 3 )) && die "rsync failed 3 times."
        sleep 5
    done
else
    info "No rsync."
fi

if confirm "Build and upload the Ubuntu PPA packages (${PPA_SERIES[*]})?"; then
    cd "$DEFAULT_DIR/$NAME"
    STAMP=$(mktemp)
    first=1
        for series in "${PPA_SERIES[@]}"; do
        dch -i -D "$series" "${series^} Upload to ppa"
        # -sa : always include the orig tarball, so each upload is self-contained
        debuild --no-lintian -S -sa -k"$PPA_KEY"
    done

    cd "$DEFAULT_DIR"
    while IFS= read -r -d '' changes; do
        dput "$PPA_NAME" "$changes"
    done < <(find . -maxdepth 1 -name 'qelectrotech_*_source.changes' -newer "$STAMP" -print0)
    rm -f "$STAMP"
else
    info "No PPA upload."
fi

step "Done: $NAME"
