// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 John Crispin <john@phrozen.org>

'use strict';

import { append, append_raw, append_string, dump_config, flush_config } from 'wifi.common';
import * as iface from 'wifi.iface';
import { basename, glob, popen, readfile, realpath } from 'fs';

const OPTION_ARRAY = 1;
const OPTION_STRING = 3;
const OPTION_INT = 5;
const OPTION_BOOL = 7;

const GEN_NONE = 0;
const GEN_HT = 1;
const GEN_VHT = 2;
const GEN_HE = 3;
const GEN_EHT = 4;

const MASTER_VAP_INDEX = 31;
const MASTER_VAP_INACTIVITY = 60;
const BSS_INDEX_MAX = 14;
const BSS_COUNT_6G = 16;
const BEAMFORMING_STREAMS_MAX = 4;
const HT_CAP_HT40 = 0x2;
const VHT_CAP_SU_BEAMFORMER = 0x800;
const VHT_CAP_SU_BEAMFORMEE = 0x1000;
const BEACON_INT = 100;
const OBSS_INTERVAL = 300;
const LOG_MODULES = 127;
const LOG_LEVEL = 2;
const EHT_CHWIDTH_320 = 9;
const CENTRE_320_LAST = 191;
const SAE_PWE_H2E = 1;
const SAE_PWE_BOTH = 2;
const VENDOR_ELEMENTS = 'dd050009860100';
const BAND_BLOCK = /\tBand [0-9]+:\n/;
const HT_CAPABILITIES = /^[ \t]*Capabilities: 0x([0-9a-f]+)$/;
const VHT_CAPABILITIES = /^[ \t]*VHT Capabilities \(0x([0-9a-f]+)\):$/;
const MACADDR = /^[0-9a-fA-F]{2}(:[0-9a-fA-F]{2}){5}$/;
const PSK_HEX = /^[0-9a-fA-F]{64}$/;
const HTMODE = /^(HT|VHT|HE|EHT)(20|40|80|160|320)([+-]?)$/;
const CHANNEL = /^[0-9]+$/;
const FREQUENCY = /\* ([0-9]+)(\.[0-9]+)? MHz/;

const ht_flags = [
	{ mask: 0x1, flag: '[LDPC]' },
	{ mask: 0x20, flag: '[SHORT-GI-20]' },
	{ mask: 0x40, flag: '[SHORT-GI-40]' },
	{ mask: 0x80, flag: '[TX-STBC]' },
	{ mask: 0x300, shift: 8, values: [ '', '[RX-STBC1]', '[RX-STBC12]', '[RX-STBC123]' ] },
	{ mask: 0x800, flag: '[MAX-AMSDU-7935]' },
	{ mask: 0x1000, flag: '[DSSS_CCK-40]' },
];

const vht_flags = [
	{ mask: 0x10, flag: '[RXLDPC]' },
	{ mask: 0x20, flag: '[SHORT-GI-80]', width: 80 },
	{ mask: 0x40, flag: '[SHORT-GI-160]', width: 160 },
	{ mask: 0x80, flag: '[TX-STBC-2BY1]' },
	{ mask: 0x700, shift: 8, values: [ '', '[RX-STBC-1]', '[RX-STBC-12]', '[RX-STBC-123]', '[RX-STBC-1234]' ] },
	{ mask: VHT_CAP_SU_BEAMFORMER, flag: '[SU-BEAMFORMER]' },
	{ mask: VHT_CAP_SU_BEAMFORMEE, flag: '[SU-BEAMFORMEE]' },
	{ mask: 0x80000, flag: '[MU-BEAMFORMER]' },
	{ mask: 0x200000, flag: '[VHT-TXOP-PS]' },
	{ mask: 0x400000, flag: '[HTC-VHT]' },
	{ mask: 0x10000000, flag: '[RX-ANTENNA-PATTERN]' },
	{ mask: 0x20000000, flag: '[TX-ANTENNA-PATTERN]' },
	{ mask: 0xc, shift: 2, values: [ '', '[VHT160]', '[VHT160-80PLUS80]' ], width: 160 },
	{ mask: 0x3, shift: 0, values: [ '', '[MAX-MPDU-7991]', '[MAX-MPDU-11454]' ] },
	{ mask: 0x3800000, shift: 23, prefix: '[MAX-A-MPDU-LEN-EXP', offset: 0, lowest: 1, highest: 7 },
	{ mask: 0xe000, shift: 13, prefix: '[BF-ANTENNA-', offset: 1, lowest: 2,
	  highest: BEAMFORMING_STREAMS_MAX, needs: VHT_CAP_SU_BEAMFORMEE },
	{ mask: 0x70000, shift: 16, prefix: '[SOUNDING-DIMENSION-', offset: 1, lowest: 2,
	  highest: BEAMFORMING_STREAMS_MAX, needs: VHT_CAP_SU_BEAMFORMER },
];

const radios = {
	'2g': { ifname: 'wlan0', mac_offset: 16, hw_mode: 'g', first: 1 },
	'5g': { ifname: 'wlan2', mac_offset: 32, hw_mode: 'a', first: 36 },
	'6g': { ifname: 'wlan4', mac_offset: 48, hw_mode: 'a', first: 1 },
};

const generations = { HT: GEN_HT, VHT: GEN_VHT, HE: GEN_HE, EHT: GEN_EHT };
const chwidths = { [20]: 0, [40]: 0, [80]: 1, [160]: 2, [320]: 2 };
const op_classes_6g = { [20]: 131, [40]: 132, [80]: 133, [160]: 134, [320]: 137 };
const encryptions = [ 'none', 'psk2', 'sae', 'sae-mixed', 'owe' ];

const he_options = [
	[ 'he_su_beamformer', 1 ],
	[ 'he_su_beamformee', 1 ],
	[ 'he_mu_beamformer', 1 ],
	[ 'he_mu_edca_qos_info_queue_request', 1 ],
	[ 'he_mu_edca_ac_be_ecwmin', 15 ],
	[ 'he_mu_edca_ac_be_ecwmax', 15 ],
	[ 'he_mu_edca_ac_be_timer', 5 ],
	[ 'he_mu_edca_ac_bk_aci', 1 ],
	[ 'he_mu_edca_ac_bk_ecwmin', 15 ],
	[ 'he_mu_edca_ac_bk_ecwmax', 15 ],
	[ 'he_mu_edca_ac_bk_timer', 5 ],
	[ 'he_mu_edca_ac_vi_ecwmin', 15 ],
	[ 'he_mu_edca_ac_vi_ecwmax', 15 ],
	[ 'he_mu_edca_ac_vi_aci', 2 ],
	[ 'he_mu_edca_ac_vi_timer', 5 ],
	[ 'he_mu_edca_ac_vo_aci', 3 ],
	[ 'he_mu_edca_ac_vo_ecwmin', 15 ],
	[ 'he_mu_edca_ac_vo_ecwmax', 15 ],
	[ 'he_mu_edca_ac_vo_timer', 5 ],
];

export const options = {
	name: 'iwlwav',
	device: [
		[ 'path', OPTION_STRING ],
		[ 'band', OPTION_STRING ],
		[ 'channel', OPTION_STRING ],
		[ 'htmode', OPTION_STRING ],
		[ 'country', OPTION_STRING ],
		[ 'txpower', OPTION_INT ],
		[ 'beacon_int', OPTION_INT ],
		[ 'macaddr_base', OPTION_STRING ],
		[ 'hostapd_options', OPTION_ARRAY ],
	],
	iface: [
		[ 'ssid', OPTION_STRING ],
		[ 'encryption', OPTION_STRING ],
		[ 'key', OPTION_STRING ],
		[ 'hidden', OPTION_BOOL ],
		[ 'ieee80211w', OPTION_INT ],
		[ 'macaddr', OPTION_STRING ],
		[ 'hostapd_bss_options', OPTION_ARRAY ],
	],
	vlan: [],
	station: [],
};

export function radio_ifname(band) {
	return radios[band]?.ifname;
};

export function macaddr_derive(base, band, vap_index) {
	let low = hex(replace(substr(base, 9), ':', ''));

	low = (((low + radios[band].mac_offset) & 0xfffff0) + vap_index) & 0xffffff;

	return lc(substr(base, 0, 8)) + sprintf(':%02x:%02x:%02x', low >> 16, (low >> 8) & 0xff, low & 0xff);
};

function frequency_band(frequency) {
	if (frequency > 5900)
		return '6g';
	if (frequency > 4000)
		return '5g';
	if (frequency > 2000)
		return '2g';
	return null;
}

export function info_bands(info) {
	let bands = [];

	for (let line in split(info ?? '', '\n')) {
		let m = match(line, FREQUENCY);
		if (!m || index(line, 'disabled') >= 0)
			continue;
		push(bands, frequency_band(+m[1]));
	}

	return uniq(filter(bands, (band) => band != null));
};

function block_word(block, pattern) {
	for (let line in split(block, '\n')) {
		let m = match(line, pattern);
		if (m)
			return hex(m[1]);
	}

	return 0;
}

export function info_capabilities(info, band) {
	for (let block in split(info ?? '', BAND_BLOCK)) {
		if (index(info_bands(block), band) < 0)
			continue;

		return {
			ht_capab: block_word(block, HT_CAPABILITIES),
			vht_capab: block_word(block, VHT_CAPABILITIES),
		};
	}

	return { ht_capab: 0, vht_capab: 0 };
};

export function phy_info(phy) {
	let pipe = popen(`iw phy ${phy} info`, 'r');
	if (!pipe)
		return null;

	let info = pipe.read('all');
	pipe.close();

	return info;
};

function phy_index(phy) {
	return +trim(readfile(`/sys/class/ieee80211/${phy}/index`));
}

export function phy_path(phy) {
	let device = `/sys/class/ieee80211/${phy}/device`;
	let path = replace(realpath(device), /^\/sys\/devices\//, '');

	if (match(path, /^platform\/.*\/pci/))
		path = replace(path, /^platform\//, '');

	let phys = sort(map(glob(`${device}/ieee80211/*`), basename), (a, b) => phy_index(a) - phy_index(b));
	let offset = index(phys, phy);

	return offset > 0 ? `${path}+${offset}` : path;
};

function channel_parse(channel) {
	if (channel == null || channel == 'auto')
		return 0;
	if (!match('' + channel, CHANNEL))
		return null;
	return +channel;
}

function htmode_parse(htmode) {
	if (htmode == null || htmode == 'NOHT')
		return { gen: GEN_NONE, width: 20 };

	let m = match(htmode, HTMODE);
	if (!m)
		return null;

	return { gen: generations[m[1]], width: +m[2], secondary: m[3] };
}

function htmode_valid(band, mode) {
	if (mode.secondary && (mode.gen != GEN_HT || mode.width != 40))
		return false;
	if (mode.width == 320)
		return band == '6g' && mode.gen == GEN_EHT;
	if (band == '2g')
		return mode.width <= 40;
	if (band == '5g')
		return mode.gen >= GEN_VHT || mode.width <= 40;
	return mode.gen >= GEN_HE;
}

function radio_plan(config, env) {
	let radio = radios[config.band];
	let ht_capab = env.ht_capab ?? 0;
	let vht_capab = env.vht_capab ?? 0;
	if (!radio)
		return { error: 'INVALID_BAND' };

	let channel = channel_parse(config.channel);
	if (channel == null)
		return { error: 'INVALID_CHANNEL' };

	let mode = htmode_parse(config.htmode);
	if (!mode || !htmode_valid(config.band, mode))
		return { error: 'INVALID_HTMODE' };

	let ieee80211n = config.band != '6g' && mode.gen >= GEN_HT;
	if (ieee80211n && mode.width >= 40 && !(ht_capab & HT_CAP_HT40))
		return { error: 'HT40_NOT_SUPPORTED' };

	return {
		...radio, ...mode, channel, ht_capab, vht_capab, ieee80211n,
		band: config.band,
		first: (config.band == '5g' && channel >= 149) ? 149 : radio.first,
		vendor_vht: config.band == '2g' && ieee80211n && vht_capab != 0,
		ieee80211ac: config.band == '5g' && mode.gen >= GEN_VHT,
		ieee80211ax: mode.gen >= GEN_HE,
		ieee80211be: mode.gen >= GEN_EHT,
	};
}

function centre_index(first, channel, width) {
	let span = width / 5;

	return first + int((channel - first) / span) * span + width / 10 - 2;
}

function ht_secondary(plan) {
	if (plan.width < 40)
		return '';
	if (!plan.channel)
		return '[HT40+][HT40-]';
	if (plan.secondary)
		return `[HT40${plan.secondary}]`;
	if (plan.band == '2g')
		return plan.channel >= 8 ? '[HT40-]' : '[HT40+]';
	return ((plan.channel - plan.first) / 4) % 2 ? '[HT40-]' : '[HT40+]';
}

function capability_flag(entry, word, width) {
	if (width < (entry.width ?? 0) || (entry.needs && !(word & entry.needs)))
		return '';
	if (entry.flag)
		return (word & entry.mask) ? entry.flag : '';

	let value = (word & entry.mask) >> entry.shift;
	if (entry.values)
		return entry.values[value] ?? '';

	value = min(value + entry.offset, entry.highest);

	return value >= entry.lowest ? `${entry.prefix}${value}]` : '';
}

function capability_flags(table, word, width) {
	return join('', map(table, (entry) => capability_flag(entry, word, width)));
}

function op_class_5g(plan) {
	if (plan.width == 160)
		return 129;
	if (plan.width == 80)
		return 130;
	if (plan.channel >= 36 && plan.channel <= 64)
		return 116;
	if (plan.channel >= 100 && plan.channel <= 144)
		return 121;
	if (plan.channel >= 149 && plan.channel <= 161)
		return 124;
	if (plan.channel > 161 && plan.channel <= 177)
		return 125;
	return 130;
}

function centres_6g(plan) {
	if (!plan.channel)
		return {};
	if (plan.width == 20)
		return { he: plan.channel, eht: plan.channel };
	if (plan.width < 320) {
		let centre = centre_index(plan.first, plan.channel, plan.width);
		return { he: centre, eht: centre };
	}

	let eht = min(centre_index(plan.first, plan.channel, plan.width), CENTRE_320_LAST);

	return { he: plan.channel < eht ? eht - 16 : eht + 16, eht };
}

function width_append_2g(plan) {
	if (plan.ieee80211n)
		append('obss_interval', OBSS_INTERVAL);
	append('op_class', plan.channel == 14 ? 82 : 81);
}

function width_append_5g(plan) {
	let chwidth = chwidths[plan.width];
	let centre = (plan.channel && plan.width >= 40) ? centre_index(plan.first, plan.channel, plan.width) : 0;

	append('op_class', op_class_5g(plan));
	if (!plan.ieee80211ac)
		return;

	append('ieee80211ac', 1);
	append('vht_oper_chwidth', chwidth);
	append('vht_oper_centr_freq_seg0_idx', centre);
	if (plan.ieee80211ax) {
		append('he_oper_chwidth', chwidth);
		append('he_oper_centr_freq_seg0_idx', centre);
	}
	if (plan.ieee80211be) {
		append('eht_oper_chwidth', chwidth);
		append('eht_oper_centr_freq_seg0_idx', centre);
	}
}

function width_append_6g(plan) {
	let centres = centres_6g(plan);

	append('op_class', (plan.width == 20 && plan.channel == 2) ? 136 : op_classes_6g[plan.width]);
	append('he_oper_chwidth', chwidths[plan.width]);
	if (plan.ieee80211be) {
		append('eht_oper_chwidth', plan.width == 320 ? EHT_CHWIDTH_320 : chwidths[plan.width]);
		append('eht_oper_centr_freq_seg0_idx', centres.eht);
	}
	append('he_oper_centr_freq_seg0_idx', centres.he);
	append('max_bss', BSS_COUNT_6G);
}

const width_append = {
	'2g': width_append_2g,
	'5g': width_append_5g,
	'6g': width_append_6g,
};

function radio_append(plan, config) {
	append('driver', 'nl80211');
	append('logger_syslog', LOG_MODULES);
	append('logger_syslog_level', LOG_LEVEL);
	append('logger_stdout', LOG_MODULES);
	append('logger_stdout_level', LOG_LEVEL);
	if (config.country) {
		append('country_code', config.country);
		append('ieee80211d', 1);
		append('ieee80211h', plan.band == '5g' ? 1 : null);
	}
	append('hw_mode', plan.hw_mode);
	append('beacon_int', config.beacon_int ?? BEACON_INT);
	append('channel', plan.channel || 'acs_smart');

	if (plan.ieee80211n) {
		append('ieee80211n', 1);
		append('ht_capab', ht_secondary(plan) + capability_flags(ht_flags, plan.ht_capab, plan.width));
	}
	width_append[plan.band](plan);
	if (plan.ieee80211ac || plan.vendor_vht)
		append('vht_capab', capability_flags(vht_flags, plan.vht_capab, plan.width));

	if (plan.ieee80211ax) {
		append('ieee80211ax', 1);
		for (let option in he_options)
			append(option[0], option[1]);
	}
	if (plan.ieee80211be)
		append('ieee80211be', 1);
	append('acs_num_scans', 1);

	for (let raw in config.hostapd_options)
		append_raw(raw);
}

function key_passphrase(key) {
	let n = length(key ?? '');

	return n >= 8 && n <= 63;
}

function bss_keys(bss) {
	let passphrase = key_passphrase(bss.key);

	switch (bss.auth_type) {
	case 'psk':
		if (match(bss.key ?? '', PSK_HEX))
			bss.wpa_psk = bss.key;
		else if (passphrase)
			bss.wpa_passphrase = bss.key;
		else
			return 'INVALID_WPA_PSK';
		break;

	case 'psk-sae':
		if (!passphrase)
			return 'SAE_NO_PASSWORD';
		bss.wpa_passphrase = bss.key;
		bss.sae_password = bss.key;
		break;

	case 'sae':
		if (!passphrase)
			return 'SAE_NO_PASSWORD';
		bss.sae_password = bss.key;
		break;
	}

	return null;
}

function bss_mfp(bss, band) {
	if (!bss.wpa)
		return 0;
	if (band == '6g' || index([ 'sae', 'owe' ], bss.auth_type) >= 0)
		return 2;
	return max(bss.ieee80211w ?? 0, 1);
}

function bss_security(bss, config) {
	bss.encryption = iface.encryption_band(bss.encryption ?? 'none', config.band, null);
	if (index(encryptions, bss.encryption) < 0)
		return 'UNSUPPORTED_ENCRYPTION';

	iface.parse_encryption(bss, config, {}, false);

	let reason = bss_keys(bss);
	if (reason)
		return reason;

	bss.ieee80211w = bss_mfp(bss, config.band);
	bss.okc = index([ 'sae', 'psk-sae', 'owe' ], bss.auth_type) >= 0;
	iface.wpa_key_mgmt(bss, config.band);

	return null;
}

function bss_refusal(bss, config, number) {
	if (bss.mode != 'ap')
		return 'UNSUPPORTED_MODE';
	if (number > BSS_INDEX_MAX)
		return 'TOO_MANY_BSS';
	if (!length(bss.ssid))
		return 'NO_SSID';
	if (!match(bss.macaddr, MACADDR))
		return 'INVALID_MACADDR';

	return bss_security(bss, config);
}

function bss_append_keys(bss, band) {
	append('wpa_passphrase', bss.wpa_passphrase);
	append('wpa_psk', bss.wpa_psk);
	append('sae_password', bss.sae_password);
	if (bss.sae_password) {
		append('sae_require_mfp', 1);
		append('sae_pwe', band == '6g' ? SAE_PWE_H2E : SAE_PWE_BOTH);
	}
	append('auth_algs', 1);
	append('wpa', bss.wpa);
	append('wpa_pairwise', bss.wpa_pairwise);
}

function bss_append_rsn(bss) {
	if (!bss.wpa)
		return;

	append('wpa_disable_eapol_key_retries', 0);
	append('wpa_key_mgmt', bss.wpa_key_mgmt);
	append('okc', bss.okc);
	append('disable_pmksa_caching', bss.okc ? null : 1);
}

function bss_append(kind, bss, plan) {
	append_raw('');
	append(kind, bss.ifname);
	append('ctrl_interface', '/var/run/hostapd');
	append('ap_max_inactivity', bss.ap_max_inactivity);
	append('bss_transition', 1);
	append('interworking', 1);
	append('disassoc_low_ack', 0);
	append('preamble', 1);
	append('wmm_enabled', 1);
	append('ignore_broadcast_ssid', !!bss.hidden);
	append('uapsd_advertisement_enabled', 1);
	append('mbo', 1);
	append('vendor_elements', VENDOR_ELEMENTS);
	append('vendor_vht', plan.vendor_vht ? 1 : null);
	append('ap_isolate', bss.isolate ? 1 : null);
	bss_append_keys(bss, plan.band);
	append_string('ssid2', bss.ssid);
	append('bridge', bss.bridge);
	bss_append_rsn(bss);
	append('ieee80211w', bss.ieee80211w);
	append('bssid', bss.macaddr);

	for (let raw in bss.hostapd_bss_options)
		append_raw(raw);
}

function master_vap(plan, env) {
	return {
		ifname: plan.ifname,
		mode: 'ap',
		ssid: 'dummy_ssid_' + plan.band,
		encryption: 'psk2',
		key: env.master_key,
		ieee80211w: 2,
		ap_max_inactivity: MASTER_VAP_INACTIVITY,
		macaddr: macaddr_derive(env.macaddr_base, plan.band, MASTER_VAP_INDEX),
	};
}

function bss_vap(plan, env, vif, number) {
	return {
		...vif.config,
		ifname: `${plan.ifname}.${number}`,
		bridge: vif.bridge,
		macaddr: lc(vif.config.macaddr ?? macaddr_derive(env.macaddr_base, plan.band, number)),
	};
}

export function config_generate(data, env) {
	let config = data.config;
	let plan = radio_plan(config, env);
	if (plan.error)
		return plan;
	if (!match(env.macaddr_base ?? '', MACADDR))
		return { error: 'INVALID_MACADDR_BASE' };

	let master = master_vap(plan, env);
	let error = bss_refusal(master, config, 0);
	if (error)
		return { error };

	let result = { ifname: master.ifname, macaddr: master.macaddr, vifs: [], refused: [] };
	let number = 0;

	flush_config();
	radio_append(plan, config);
	bss_append('interface', master, plan);

	for (let key, vif in data.interfaces) {
		let bss = bss_vap(plan, env, vif, ++number);
		let reason = bss_refusal(bss, config, number);

		if (reason) {
			push(result.refused, { key, ifname: bss.ifname, reason });
			continue;
		}

		bss_append('bss', bss, plan);
		push(result.vifs, { key, ifname: bss.ifname, macaddr: bss.macaddr });
	}

	result.config = dump_config();

	return result;
};
