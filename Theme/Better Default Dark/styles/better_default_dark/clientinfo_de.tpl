<!--
TeamSpeak 3 Client Infoframe Template
Copyright 2009-2017 (c) TeamSpeak Systems GmbH

The replaceable variables are embedded in "%%" like %%CLIENT_NAME%%. At this time you can 
also use %%?CLIENT_NAME%% (note the questionmark), which is a tiny "if"- query. Use it, to 
remove the whole line, if a variable is empty or just "0".

Templates can be placed in "styles/" for default theme or in a sub folder named like an available 
theme (e.g. "styles/bluesky/"). Be aware that this template will not automaticly be translated when 
displayed.

Predefined values have to be inside the html comment-tag to make sure that they will be parsed
before the replacing begins! Remove the "#" to enable.

#%%AVATAR_MAX_WIDTH%%128
#%%AVATAR_MAX_HEIGHT%%128
#%%CLIENT_SERVER_SHOW_MAX_GROUPS%%3

Replacable variables for clients:
CLIENT_NAME
CLIENT_NAME_PERCENT_ENCODED
CLIENT_CUSTOM_NICK_NAME
CLIENT_COUNTRY_TOOLTIP
CLIENT_COUNTRY_IMAGE
CLIENT_COUNTRY_IMAGE_SCALED
CLIENT_ID
CLIENT_UNIQUE_ID
CLIENT_MYTEAMSPEAK_ID
CLIENT_TALK_POWER
CLIENT_AWAY_MESSAGE
CLIENT_PLATFORM
CLIENT_VERSION
CLIENT_VERSION_SHORT
CLIENT_VERSION_STATE   [Alpha|Beta|Stable]
CLIENT_VERSION_LONG
CLIENT_DESCRIPTION
CLIENT_ICON
CLIENT_TOTALCONNECTIONS
CLIENT_CREATED
CLIENT_LASTCONNECTED
CLIENT_CONNECTED_SINCE
CLIENT_FLAG_AVATAR
CLIENT_IGNORE_AVATAR
AVATAR_MAX_WIDTH
AVATAR_MAX_HEIGHT
CLIENT_TALK_REQUEST_TIME
CLIENT_TALK_REQUEST_MSG
CLIENT_VOLUME_MODIFIER
CLIENT_CHANNEL_GROUP_NAME
CLIENT_CHANNEL_GROUP_ICON
CLIENT_SERVER_GROUP_NAME
CLIENT_SERVER_GROUP_ICON
CLIENT_DATABASE_ID
CLIENT_SERVER_SHOW_MAX_GROUPS
PLUGIN_INFO_DATA
-->

<!-- begin dummy container including tooltip (single line html table) -->

<div class="InfoFrame" title="<table><tr><td><b><nobr>%%TR_CLIENT_CREATED%%:&nbsp;</nobr></b></td><td><nobr>%%CLIENT_CREATED%%</nobr></td></tr><tr><td><b><nobr>%%TR_CLIENT_LASTCONNECTED%%:&nbsp;</nobr></b></td><td><nobr>%%CLIENT_LASTCONNECTED%%</nobr></td></tr><tr><td><b><nobr>%%TR_CLIENT_TOTALCONNECTIONS%%:&nbsp;</nobr></b></td><td><nobr>%%CLIENT_TOTALCONNECTIONS%%</nobr></td></tr><tr><td colspan=2><hr /></td></tr><tr><td><b><nobr>%%TR_CLIENT_VERSION%%:&nbsp;</nobr></b></td><td><nobr>%%CLIENT_VERSION%% %%CLIENT_VERSION_STATE%%</nobr></td></tr></table>">

  <div class="InfoFrame_Title" dir="LTR">
  <p> <img src="styles:/better_default_dark/img/teamspeak.png" /> <span style="color: #ff0000;"><strong>Client</strong></span> Informationen <strong>[DE]</strong></p>
  </div>
  
  <hr />

  <!-- begin basic info table // starting info -->

  <table class="InfoFrame_Table">
	<tr><td class="Label">Benutzername:</td><td><a href="client://%%CLIENT_ID%%/%%CLIENT_UNIQUE_ID%%~%%CLIENT_NAME_PERCENT_ENCODED%%" class="TextMessage_UserLink">
    &nbsp;%%CLIENT_NAME%%&nbsp;</a>
    <span class="InfoFrame_CustomNick" title="Custom Nickname"><span style="color: #008000;">[%%?CLIENT_CUSTOM_NICK_NAME%%]</span></span></td></tr>
    <tr>
      <td class="Bottom Label">Client Version:</td>
	  <td class="Bottom">%%CLIENT_VERSION_LONG%%</td>
    </tr>
	<tr><td class="Label">Version Nummer:</td><td>%%?CLIENT_VERSION_SHORT%%</td></tr>
	<tr><td class="Label">Version Status:</td><td>%%?CLIENT_VERSION_STATE%%</td></tr>
	<tr><td class="Label">Plattform:</td><td>%%CLIENT_PLATFORM%%</td> » <img src="styles:/better_default_dark/img/%%CLIENT_PLATFORM%%.png" alt="" title="%%CLIENT_PLATFORM%%" /></tr>
    <tr><td class="Label">%%TR_CLIENT_CONNECTED_SINCE%%:</td><td>%%CLIENT_CONNECTED_SINCE%%</td></tr>
    <tr><td class="Label">%%?TR_CLIENT_DESCRIPTION%%:</td><td>%%?CLIENT_DESCRIPTION%%</td></tr>
    <tr><td class="Label">%%?TR_CLIENT_VOLUME_MODIFIER%%:</td><td class="Important">%%?CLIENT_VOLUME_MODIFIER%% dB</td></tr>
	<hr />
	<tr><td class="Label">Client ID:</td><td>%%CLIENT_ID%%</td></tr>
	<tr><td class="Label">Client UID:</td><td>%%CLIENT_UNIQUE_ID%%</td></tr>
	<tr><td class="Label">Client Datenbank-ID:</td><td>%%CLIENT_DATABASE_ID%%</td></tr>
	<tr><td class="Label">Client myTeamSpeak ID:</td><td>%%?CLIENT_MYTEAMSPEAK_ID%%</td></tr>
	<hr />
	<tr><td class="Label">%%TR_CLIENT_CREATED%%:</td><td>%%CLIENT_CREATED%%</td></tr>
	<tr><td class="Label">%%TR_CLIENT_LASTCONNECTED%%:</td><td>%%CLIENT_LASTCONNECTED%%</td></tr>
	<tr><td class="Label">%%TR_CLIENT_TOTALCONNECTIONS%%:</td><td>%%CLIENT_TOTALCONNECTIONS%%</td></tr>
	<tr><td class="Label">Land:</td><td>%%?CLIENT_COUNTRY_TOOLTIP%%</td></tr>
	<tr><td class="Label">National Flagge:</td><td>%%?CLIENT_COUNTRY_IMAGE_SCALED%%</td></tr>
	<hr />
	<tr><td class="Label">Client Sprechberechtigung:</td><td>%%?CLIENT_TALK_POWER%%</td></tr>
	<tr><td class="Label">Abwesend (AFK) Nachricht::</td><td>%%?CLIENT_AWAY_MESSAGE%%</td></tr>
	<tr><td class="Label">Sprechberechtigung Anforderung (Nachricht):</td><td>%%?CLIENT_TALK_REQUEST_MSG%%</td></tr>
	<tr><td class="Label">Sprechberechtigung Anforderung (Uhrzeit):</td><td>%%?CLIENT_TALK_REQUEST_TIME%%</td></tr>
	
		<table>%%??CLIENT_FLAG_BADGES%%
	  %%??CLIENT_FLAG_BADGES%%  <tr>
	  %%??CLIENT_FLAG_BADGES%%    <td colspan="%%CLIENT_FLAG_BADGES%%" class="Label Space-Top">%%TR_CLIENT_BADGE_SHOWCASE%%:</td>
	  %%??CLIENT_FLAG_BADGES%%  </tr>
	  %%??CLIENT_FLAG_BADGES%%  <tr>
	  %%??CLIENT_FLAG_BADGES%%    <td class="Badge" title="<b>%%CLIENT_BADGE_NAME%%</b><br />%%CLIENT_BADGE_DESCRIPTION%%">%%CLIENT_BADGE_ICON_LARGE%%</td>
	  %%??CLIENT_FLAG_BADGES%%  </tr>
	  %%??CLIENT_FLAG_BADGES%%</table></tr>
	
  </table>
	
  </table>

  <!-- begin plugin info table -->

  <br /><table class="InfoFrame_Table">%%?PLUGIN_INFO_DATA%%</table>

  <!-- begin permission info table -->

  <table class="InfoFrame_Table Space-Bot">
    <tr><td class="Label Space-Top">%%TR_CLIENT_SERVER_GROUPS%%:</td></tr>
    <tr><td class="List">
	  <table>
		<tr valign="middle"><td>%%CLIENT_SERVER_GROUP_ICON%%</td><td>%%CLIENT_SERVER_GROUP_NAME%%</td></tr>
	  </table>
    </td></tr>
    <tr><td class="Label Space-Top">%%TR_CLIENT_CHANNEL_GROUP%%:</td></tr>
    <tr><td class="List">
	  <table>
		<tr valign="middle"><td>%%CLIENT_CHANNEL_GROUP_ICON%%</td><td>%%CLIENT_CHANNEL_GROUP_NAME%%</td></tr>
	  </table>
    </td></tr>
    <tr><td class="Important"><br />*** %%?TR_CLIENT_TALK_REQUEST_TIME%%</td></tr>
    <tr><td class="Important">&nbsp;&nbsp;&nbsp;&nbsp;(%%?CLIENT_TALK_REQUEST_MSG%%)</td></tr>
  </table>

</div>
