#!/usr/bin/env ucode
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 John Crispin <john@phrozen.org>

'use strict';

import * as uci from 'uci';
import { lsdir } from 'fs';
import * as iwlwav from 'wifi.iwlwav';

const bands_order = [ '6g', '5g', '2g' ];

const defaults = {
	'2g': { channel: '1', htmode: 'HE20', country: '', encryption: 'none' },
	'5g': { channel: '36', htmode: 'HE80', country: '', encryption: 'none' },
	'6g': { channel: '37', htmode: 'HE80', country: '00', encryption: 'owe' },
};

let config = uci.cursor().get_all('wireless') ?? {};
let idx = 0;
let commit;

function radio_exists(path) {
	for (let name, section in config)
		if (section['.type'] == 'wifi-device' && section.path == path)
			return true;

	return false;
}

function radio_add(path, band) {
	while (config[`radio${idx}`])
		idx++;

	let name = 'radio' + idx;
	let s = 'wireless.' + name;
	let si = 'wireless.default_' + name;
	let radio = defaults[band];

	print(`set ${s}=wifi-device
set ${s}.type='iwlwav'
set ${s}.path='${path}'
set ${s}.band='${band}'
set ${s}.channel='${radio.channel}'
set ${s}.htmode='${radio.htmode}'
set ${s}.country='${radio.country}'

set ${si}=wifi-iface
set ${si}.device='${name}'
set ${si}.network='lan'
set ${si}.mode='ap'
set ${si}.ssid='OpenWrt'
set ${si}.encryption='${radio.encryption}'
set ${si}.key=''
set ${si}.disabled='1'

`);
	config[name] = {};
	commit = true;
}

for (let phy in sort(lsdir('/sys/class/ieee80211') ?? [])) {
	let bands = iwlwav.info_bands(iwlwav.phy_info(phy));
	let band = filter(bands_order, (b) => index(bands, b) >= 0)[0];
	let path = iwlwav.phy_path(phy);

	if (!band || radio_exists(path))
		continue;

	radio_add(path, band);
}

if (commit)
	print('commit wireless\n');
