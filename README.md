# <img src="elve-shot.png" height="48px" width="auto"> **Elve-Shot**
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
<img width="1919" height="654" alt="image" src="https://github.com/user-attachments/assets/f27ac4d7-80ea-4ae5-8050-8702474bf426" />




## Build and install

    sudo apt install cmake g++ dpkg-dev qt6-base-dev
    ./build-deb.sh
    sudo apt install ./dist/elve-shot_1.3.0_amd64.deb
    elve-shot-keys add       # bind Print, as your normal user

Log out and back in on KDE. `elve-shot-keys remove` unbinds it.
