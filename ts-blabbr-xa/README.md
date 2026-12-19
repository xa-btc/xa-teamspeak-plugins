# TS-Blabbr XA

TS-Blabbr XA adds a timestamp and a clickable speaker name to your TeamSpeak 3 channel chat whenever someone starts speaking. Click the trash button in the upper-right corner of chat to clear the voice entries from your local display. Typed messages stay visible.

## Clear server connection events

In the **server** text tab, click the trash button in the upper-right corner to remove displayed English-language client connects, disconnects, and drops, including custom disconnect reasons. It also clears notices that the server assigned the "Basic" channel group to a user. Manual role assignments, kicks, bans, channel moves, and ordinary messages stay visible. Clearing applies to that tab’s local display. New events appear normally.

## Speaker name color

Open **Tools → Options → Addons → Plugins**, select **TS-Blabbr XA**, and click **Settings**. Choose a color and click **OK**. New voice entries use that color for the speaker’s name. The default is green, and TeamSpeak remembers your choice across restarts.

## Before and after clearing voice logs

The screenshots use a fictional microphone check. Before clearing, three voice entries appear among four typed messages.

![Three timestamped speaker entries mixed with four typed messages](voice-logs-before.png)

After clearing, the four typed messages remain.

![The same conversation after the voice entries have been cleared](voice-logs-after.png)

[Download TS-Blabbr XA 1.2.1](https://github.com/xa-btc/xa-teamspeak-plugins/raw/refs/heads/main/ts-blabbr-xa/TS-Blabbr%20XA%201.2.1.ts3_plugin) · [Build from source](../README.md#build-from-source)
