# TeamSpeak 3 plugins and theme

Four client plugins for TeamSpeak 3 on 64-bit Windows and a dark TeamSpeak 3 theme. Each download installs independently. Open a plugin’s source folder to inspect or edit the version packaged here.

| Plugin | What it does | Download | Source |
| --- | --- | --- | --- |
| Activity Tracking | Ranks speakers, messages, and total time across visits, including users who have left. Use `!activity 1w` to send a weekly PNG to Discord. | [1.12.0 package](Activity%20Tracking/Activity%20Tracking%201.12.0.ts3_plugin) | [Source and usage guide](Activity%20Tracking/) |
| Auto Neutral Contacts | Adds visible users as neutral contacts while connected and preserves existing contact settings. Requires the supported TeamSpeak 3.6.2 Windows x64 executable. | [1.0.1 package](Auto%20Neutral%20Contacts/Auto%20Neutral%20Contacts%201.0.1.ts3_plugin) | [Source and usage guide](Auto%20Neutral%20Contacts/) |
| New User | Highlights Guest server-group members in the channel tree with a configurable name color and optional warning icon. | [1.0.1 package](New%20User/New%20User%201.0.1.ts3_plugin) | [Source and usage guide](New%20User/) |
| TS-Blabbr XA | Adds local, timestamped speaker entries to channel chat. Clear channel voice logs, server connection events, and automatic Basic channel group assignments. | [1.2.1 package](https://github.com/xa-btc/xa-teamspeak-plugins/raw/refs/heads/main/ts-blabbr-xa/TS-Blabbr%20XA%201.2.1.ts3_plugin) | [Source and examples](ts-blabbr-xa/) |

## Better Default Dark

A dark adaptation of MCG’s Better Default theme, with charcoal channel and chat panels and updated text colors. [Download the theme](Theme/dist/BetterDefaultDark.ts3_style) · [Preview, editable source, and install guide](Theme/README.md)

## Install the plugins

1. Open the package link for the plugin you want. On GitHub, choose **Download raw file** and save the file with its `.ts3_plugin` extension.
2. Open the file with the TeamSpeak 3 Package Installer and choose **Install**. Restart the client if prompted.
3. In **Tools → Options → Addons → Plugins**, enable the plugin. Activity Tracking and New User have settings there. Open **Settings** for TS-Blabbr XA to choose the speaker name color.

The packages target TeamSpeak 3 plugin API 26. Activity Tracking stores observed identities, names, and daily totals in the collector’s TeamSpeak profile. For bridge attribution, enter your relay identity in the plugin settings. [Activity Tracking guide](Activity%20Tracking/README.md)

## Screenshots

### Activity Tracking

| Weekly connection leaderboard | Exported activity chart |
| --- | --- |
| ![Five users ranked by total connected time with two still in the channel](Activity%20Tracking/leaderboards-example.png) | ![Chart of speaking time, message counts, total connected time, and channel occupancy](Activity%20Tracking/chart-example.png) |

### New User

Pip has only the Guest group and appears in red with a warning icon.

![Channel tree showing Pip highlighted beneath two regular members](New%20User/guest-example.png)

### TS-Blabbr XA

| Before clearing voice logs | After clearing voice logs |
| --- | --- |
| ![Channel chat with three speaker entries among four typed messages](ts-blabbr-xa/voice-logs-before.png) | ![The four typed messages remaining after the speaker entries are cleared](ts-blabbr-xa/voice-logs-after.png) |

### Better Default Dark

![Dark TeamSpeak theme showing the channel tree, client information panel, and chat](Theme/preview.png)

## Build from source

Install Visual Studio 2022 with the x64 C++ tools and Windows SDK, CMake 3.21 or later, Qt 5.15.2 for MSVC x64, and the TeamSpeak 3 client plugin SDK for API 26. In PowerShell, set the two dependency paths below to your installations. Run these commands from the plugin folder you want to build.

```powershell
$qt = 'C:/SDK/Qt/5.15.2/msvc2019_64'
$sdk = 'C:/SDK/ts3client-pluginsdk-26'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=$qt" "-DTS3_SDK_DIR=$sdk"
cmake --build build --config Release
```

The compiled DLL is in `build/Release/`. To package an edited build, create a ZIP with the supplied `package.ini` at its root and the compiled DLL under `plugins/`, then change the ZIP extension to `.ts3_plugin`. Update the plugin and manifest versions when distributing a new version.

## License

The plugin source and packages are licensed under the GNU Affero General Public License, version 3 or later. [Full license](LICENSE)

Better Default Dark retains its original credits and copyright notices. [Theme credits](Theme/README.md#credits)
