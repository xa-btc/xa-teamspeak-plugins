# Activity Tracking

[Download Activity Tracking 1.12.0](Activity%20Tracking%201.12.0.ts3_plugin) for TeamSpeak 3 on 64-bit Windows. Install the package on the PC that stays in the monitored channel. Under **Tools → Options → Addons → Plugins**, enable Activity Tracking and open **Settings**.

On the **Leaderboards** tab, choose a channel, period, and metric. **Activity rank** sorts speakers by time spoken, texters by message count, and **Total connected time** by time across all visits. Users who leave the channel keep their place in the rankings for the selected period.

Set Speaking, Text, and Longest connected independently to Top 10 or Top 20 in Settings, then click **Save settings**. Defaults are 10 speakers, 10 texters, and 20 users by connection time. The limits apply to Activity rank, chat leaderboards, and ranked charts. Alphabetical lists keep all users available for account management.

## Screenshot examples

Select **Total connected time**, **7d**, and **Activity rank**. In this fictional example, Avery leads with 2.5 days across two visits. Morgan and Sam are the only users still connected.

![Seven-day leaderboard showing five ranked users and two connected now](leaderboards-example.png)

Select **Voice**, **Text**, and **Connections** under **Include in image**, then click **Copy chart image**. The exported chart combines speaking time, message counts, total connected time, and channel occupancy.

![Exported chart ranking five users by total connected time with two currently connected](chart-example.png)

## Discord activity reports

On the TeamSpeak collector PC, open **Activity Tracking → Settings**, paste the destination channel's Discord webhook URL, then click **Save settings**. The collector saves the URL using Windows protection for the current user. Clear the field and save to disable posting.

Anyone in the monitored TeamSpeak channel can type `!activity 1w` to send the full PNG and a period-specific caption to Discord. The chart includes speaking, text, total connected time, and channel occupancy using the configured ranking limits. Collection and posting run with the dashboard closed. Each channel can request one report per minute.

Use `1d`, `24h`, or `24hr` for 24 hours, `1w` or `7d` for seven days, `1m` or `30d` for 30 days, `3m` or `90d` for 90 days, `6m` or `180d` for 180 days, `1y` or `360d` for 360 days, and `all` for all recorded activity. A bare `!activity` uses seven days.

## Chat commands

Anyone can privately message the bridge with a command. To allow the commands below in channel chat, enter the administrators’ TeamSpeak UUIDs in Settings and click **Save settings**. The public `!activity` command works separately when a Discord webhook is configured. Channel commands receive channel replies. The bridge handles recognized private commands without opening a new local chat tab and ends the command conversation after sending its reply. Ordinary private messages retain their normal chat behavior. The default is the last 7 days. Use 24h, 7d, 30d, 90d, 180d, 360d, or all. Existing day, week, and month commands select 24h, 7d, and 30d.

| Command | Reply |
| --- | --- |
| !lbvc | Top speakers by total speaking time |
| !lbtxt | Top texters by channel message count |
| !lbtime | Total time across all visits, including users who have left |
| !lbconn | Longest single stay per user |
| !lb or !leaderboard | Speaking, text, and total connected time rankings |
| !stats | The requesting admin's minutes, speaking turns, messages and words |

Rankings are specific to the bridge connection's channel. Each timeframe counts back from now in elapsed 24-hour increments, including across daylight-saving changes. Older and imported daily-only voice or text totals count when the whole older day fits. On the partially covered oldest day, only timestamped activity counts. With an empty allowlist, the commands in this table are available only by private message. The running account contributes its own voice and channel text, so it can test collection directly. The optional Voice bridge UUID gives that identity the label Discord voice bridge in voice rankings. Other TeamSpeak voices and messages keep their native identities. Configure individual command administrators using their native TS3 identities.

## Text bridge attribution

Enter your relay account’s TeamSpeak UUID in Settings to enable sender attribution. The Text bridge UUID field starts empty. Each labeled channel message counts toward the sender shown on its plate. `[Name]` identifies Discord and `[TG-Name]` identifies Telegram. The relay also uses blue (#0088cc) for Telegram plates without the TG- prefix. Rankings show names such as Alex (Telegram) and Alex (Discord) separately. Case-only differences share a total within each platform. A changed username starts a new total, and users sharing a plate name on the same platform share a total. Words are counted after the plate. Unlabeled relay chunks appear under Text bridge (unclassified). Earlier platform totals remain available as recorded because they contain no sender names.

## Connected users

Connections shows the current channel roster, including the tracking client, and counts connected TeamSpeak clients independently of ranking exclusions. The bridge samples the channel every five seconds and stores the highest sampled headcount per minute. The chart shows the peak observed concurrent count in each displayed time interval. Offline intervals appear as gaps. Occupancy history begins with version 1.3.0. Voice and text charts use existing activity totals.

## Collection and storage

Voice time starts on a non-whisper transmission reported in the bridge's channel. Each observed start counts as a turn, including overlapping speakers. A transmission already in progress when the plugin loads can be missed until the next start. Channel messages contribute words and message counts. Recognized commands and private conversations are excluded from rankings. Discord audio played through the bridge microphone has no per-Discord-user identity in TeamSpeak.

The plugin stores daily totals, TeamSpeak identities, display names and observed channel names in activity_tracking/activity.sqlite inside the TeamSpeak config folder. Admin and exclusion settings live beside it in settings.ini. Voice time is checkpointed about every five seconds and on observed stops. Choosing a different observing channel or disconnecting creates a gap in coverage. Keep the plugin enabled on one collector PC for each intended set of totals. Separate installations maintain independent databases.

## Total connected time

Select **Total connected time** or use `!lbtime week` to rank everyone with recorded time in the selected channel and period, including users who have left. The plugin adds time across visits, counts overlapping visits from linked accounts once, and applies the Top 10 or Top 20 limit after ranking. The **Connections** option in **Copy chart image**, `!activity`, and `!lb` use the same ranking. Only the live roster and the **connected now** count depend on who is currently in the channel.

## Longest connected

Select **Longest connected** and **Activity rank** to see each TeamSpeak user's longest continuous observed stay in the selected channel. Use `!lbconn week` or `!lbconn all` for the configured number of users. Ongoing stays update about every five seconds. Leaving and returning starts a separate stay. Each rolling window counts only the portion of a stay inside that period. Linked identities share a leaderboard row and use their longest single stay. Collection starts when the plugin observes the room. Older headcounts and Discord text history contain no individual connection durations.

## Link activity accounts

On the collector PC, right-click a labeled Telegram or Discord message in TeamSpeak channel chat, or a user row in the Activity Tracking leaderboard. Choose **Link activity account**, select a recorded account on this server, then click **Link accounts**. The selected name becomes the leaderboard name unless one group already has a TeamSpeak account, which takes priority. Linking two groups that both have a TeamSpeak identity uses the selected group's TeamSpeak identity.

Links apply across rooms on the same server. Each room and period still shows its own totals. Historical imports and future activity retain their original identities and count toward the linked name. Deleting a combined text row clears the selected period for all its linked accounts. Links affect reporting only. Command permissions still use the original TeamSpeak identity.

## Text history

Select the destination room in Leaderboards, choose **Import history**, and paste the exported JSON file's path. Click **Preview history**, check the destination room and dates, then click **Apply import**. Each matching sender and completed day receives the file's message and word totals. Reimporting replaces those values. The file contains daily totals and display names without message bodies. The collector continues counting new activity.

In the Text view, select a sender and click **Delete text row** to clear their counts for the selected room and period. Select **all** to remove their entire text history there. This also works for old platform aggregate rows. A later import can restore deleted counts for covered dates.

The optional exporter reads a SQLite archive with a compatible `chat_messages` table. Install Python and the regex package, then run `python export_history.py messages.sqlite3 activity-history.json --channel CHANNEL_ID --bridge RELAY_ACCOUNT_ID` from this folder. Repeat `--bridge` for additional relay accounts or omit it for a channel without relays. The exporter uses the local calendar and the preceding 90 completed days. It counts original Discord messages and Telegram senders explicitly identified by the bridge. Discord names use the archived nickname when available, then the global name or username. Discord counts come from original messages, so they can differ from the number of chunks relayed to TeamSpeak.

## Building

See the [repository build instructions](../README.md#build-from-source).
