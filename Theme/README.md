# Better Default Dark

XA’s dark adaptation of MCG’s Better Default 1.5 for TeamSpeak 3 uses a charcoal channel tree, a lighter chat background, and teal links. It includes English and German information panels for servers, channels, and clients.

The screenshot shows the theme in TeamSpeak 3 with fictional server and client details.

![Better Default Dark in TeamSpeak 3 with the channel tree, selected client information, and channel chat](preview.png)

## Install

[Download Better Default Dark 1.1.1](dist/BetterDefaultDark.ts3_style), open it with the TeamSpeak 3 Package Installer, and choose **Install**. In the client, go to **Tools → Options → Design**, select the Better Default Dark style, and click **Apply**.

## Edit and rebuild

Edit the [client stylesheet](Better%20Default%20Dark/styles/better_default_dark.qss) for window and channel colors or the [chat stylesheet](Better%20Default%20Dark/styles/better_default_dark_chat.qss) for message colors. The [asset folder](Better%20Default%20Dark/styles/better_default_dark/) contains the information-panel templates, icons, and other artwork.

From this folder, run `python build_theme.py` with Python 3 to validate the source and build `dist/BetterDefaultDark.ts3_style`.

## Credits

MCG created Better Default. XA created this dark adaptation. The inherited stylesheets and templates retain the TeamSpeak Systems GmbH copyright notices. The original 1.5 package contains no separate redistribution license. [MCG’s original release thread](https://community.teamspeak.com/t/style-better-default-extended-improved-theme-for-teamspeak-3/884)
