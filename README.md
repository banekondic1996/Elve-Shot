# Elve Shot

## Build and install

    sudo apt install cmake g++ dpkg-dev qt6-base-dev
    ./build-deb.sh
    sudo apt install ./dist/elve-shot_1.4.0_amd64.deb
    elve-shot-keys add       # bind Print, as your normal user

Log out and back in on KDE. `elve-shot-keys remove` unbinds it.

## Use

The size slider in the tool bar (or the mouse wheel) sets brush size, or strength for Pixelate and Blur.
Configure sets what happens on launch, after a capture, and when the key is pressed again.
"Keep running in the background" makes the next capture start without loading the app.
Pixelate and Blur are cosmetic: crop or cover secrets with a filled area instead.
