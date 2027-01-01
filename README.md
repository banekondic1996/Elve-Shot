# <img src="elve-shot.png" height="48px" width="auto"> **Elve-Shot**
Screenshot app to replace Spectacle </br> </br>
**To fix:** <a href='TOFIX.md'>Link</a>

<img width="922" height="720" alt="lsd" src="https://github.com/user-attachments/assets/51cb76dd-12db-4abe-811e-8e2fb1ea4a42" />

## Build and install

    sudo apt install cmake g++ dpkg-dev qt6-base-dev
    ./build-deb.sh
    sudo apt install ./dist/elve-shot_1.3.0_amd64.deb
    elve-shot-keys add       # bind Print, as your normal user

Log out and back in on KDE. `elve-shot-keys remove` unbinds it.
