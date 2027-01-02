<img width="945" height="44" alt="image" src="https://github.com/user-attachments/assets/e4e79ac5-1fb7-4f0d-b15d-043caaa6df8a" /># <img src="elve-shot.png" height="48px" width="auto"> **Elve-Shot**
Screenshot app to replace Spectacle. </br>
**Fading bug needs to be fixed to be usable (next version)** <br>
Benefits over Spectacle are:
<pre>
-2.2x lower ram usage
-Editing brush is actually smoothing out the path
-Nicer UI
</pre>
Cons would missing languages and video recording (not planned to have video recording) </br>
</br>
**To fix:** <a href='TOFIX.md'>Link</a>

<img width="892" height="761" alt="elve-shot-shot" src="https://github.com/user-attachments/assets/ebcea0af-aec7-4440-a9a6-5d33493e7f72" /> </br>
Reasons to switch:
<img width="1920" height="1080" alt="specshot" src="https://github.com/user-attachments/assets/a9d2929e-e99d-43eb-b621-a9fd79996d25" />



## Build and install

    sudo apt install cmake g++ dpkg-dev qt6-base-dev
    ./build-deb.sh
    sudo apt install ./dist/elve-shot_1.3.0_amd64.deb
    elve-shot-keys add       # bind Print, as your normal user

Log out and back in on KDE. `elve-shot-keys remove` unbinds it.
