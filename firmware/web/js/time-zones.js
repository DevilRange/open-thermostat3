// Time zones of the Schedule page: names and POSIX rules (spec 03e, 6.3), in the order that gives the thermostat's numbers (1 = the first).
// From posix_tz_db, tzdata 2022g, MIT licence (source: third_party/README.md); only Kiev is called Kyiv.
// tests/web/week.test.js compares this text with the original.
import { FIXES } from './fixes.js';

// "City=rule"; a city without a rule has the one of the city before it, also across regions.
const REGIONS = {
  Africa: `
  Abidjan=GMT0 Accra Addis_Ababa=EAT-3 Algiers=CET-1 Asmara=EAT-3 Bamako=GMT0 Bangui=WAT-1 Banjul=GMT0 Bissau Blantyre=CAT-2 Brazzaville=WAT-1 Bujumbura=CAT-2
  Cairo=EET-2 Casablanca=<+01>-1 Ceuta=CET-1CEST,M3.5.0,M10.5.0/3 Conakry=GMT0 Dakar Dar_es_Salaam=EAT-3 Djibouti Douala=WAT-1 El_Aaiun=<+01>-1 Freetown=GMT0
  Gaborone=CAT-2 Harare Johannesburg=SAST-2 Juba=CAT-2 Kampala=EAT-3 Khartoum=CAT-2 Kigali Kinshasa=WAT-1 Lagos Libreville Lome=GMT0 Luanda=WAT-1
  Lubumbashi=CAT-2 Lusaka Malabo=WAT-1 Maputo=CAT-2 Maseru=SAST-2 Mbabane Mogadishu=EAT-3 Monrovia=GMT0 Nairobi=EAT-3 Ndjamena=WAT-1 Niamey Nouakchott=GMT0
  Ouagadougou Porto-Novo=WAT-1 Sao_Tome=GMT0 Tripoli=EET-2 Tunis=CET-1 Windhoek=CAT-2`,
  America: `
  Adak=HST10HDT,M3.2.0,M11.1.0 Anchorage=AKST9AKDT,M3.2.0,M11.1.0 Anguilla=AST4 Antigua Araguaina=<-03>3 Argentina/Buenos_Aires Argentina/Catamarca
  Argentina/Cordoba Argentina/Jujuy Argentina/La_Rioja Argentina/Mendoza Argentina/Rio_Gallegos Argentina/Salta Argentina/San_Juan Argentina/San_Luis
  Argentina/Tucuman Argentina/Ushuaia Aruba=AST4 Asuncion=<-04>4<-03>,M10.1.0/0,M3.4.0/0 Atikokan=EST5 Bahia=<-03>3 Bahia_Banderas=CST6 Barbados=AST4
  Belem=<-03>3 Belize=CST6 Blanc-Sablon=AST4 Boa_Vista=<-04>4 Bogota=<-05>5 Boise=MST7MDT,M3.2.0,M11.1.0 Cambridge_Bay Campo_Grande=<-04>4 Cancun=EST5
  Caracas=<-04>4 Cayenne=<-03>3 Cayman=EST5 Chicago=CST6CDT,M3.2.0,M11.1.0 Chihuahua=CST6 Costa_Rica Creston=MST7 Cuiaba=<-04>4 Curacao=AST4 Danmarkshavn=GMT0
  Dawson=MST7 Dawson_Creek Denver=MST7MDT,M3.2.0,M11.1.0 Detroit=EST5EDT,M3.2.0,M11.1.0 Dominica=AST4 Edmonton=MST7MDT,M3.2.0,M11.1.0 Eirunepe=<-05>5
  El_Salvador=CST6 Fort_Nelson=MST7 Fortaleza=<-03>3 Glace_Bay=AST4ADT,M3.2.0,M11.1.0 Godthab=<-02>2 Goose_Bay=AST4ADT,M3.2.0,M11.1.0
  Grand_Turk=EST5EDT,M3.2.0,M11.1.0 Grenada=AST4 Guadeloupe Guatemala=CST6 Guayaquil=<-05>5 Guyana=<-04>4 Halifax=AST4ADT,M3.2.0,M11.1.0
  Havana=CST5CDT,M3.2.0/0,M11.1.0/1 Hermosillo=MST7 Indiana/Indianapolis=EST5EDT,M3.2.0,M11.1.0 Indiana/Knox=CST6CDT,M3.2.0,M11.1.0
  Indiana/Marengo=EST5EDT,M3.2.0,M11.1.0 Indiana/Petersburg Indiana/Tell_City=CST6CDT,M3.2.0,M11.1.0 Indiana/Vevay=EST5EDT,M3.2.0,M11.1.0 Indiana/Vincennes
  Indiana/Winamac Inuvik=MST7MDT,M3.2.0,M11.1.0 Iqaluit=EST5EDT,M3.2.0,M11.1.0 Jamaica=EST5 Juneau=AKST9AKDT,M3.2.0,M11.1.0
  Kentucky/Louisville=EST5EDT,M3.2.0,M11.1.0 Kentucky/Monticello Kralendijk=AST4 La_Paz=<-04>4 Lima=<-05>5 Los_Angeles=PST8PDT,M3.2.0,M11.1.0 Lower_Princes=AST4
  Maceio=<-03>3 Managua=CST6 Manaus=<-04>4 Marigot=AST4 Martinique Matamoros=CST6CDT,M3.2.0,M11.1.0 Mazatlan=MST7 Menominee=CST6CDT,M3.2.0,M11.1.0 Merida=CST6
  Metlakatla=AKST9AKDT,M3.2.0,M11.1.0 Mexico_City=CST6 Miquelon=<-03>3<-02>,M3.2.0,M11.1.0 Moncton=AST4ADT,M3.2.0,M11.1.0 Monterrey=CST6 Montevideo=<-03>3
  Montreal=EST5EDT,M3.2.0,M11.1.0 Montserrat=AST4 Nassau=EST5EDT,M3.2.0,M11.1.0 New_York Nipigon Nome=AKST9AKDT,M3.2.0,M11.1.0 Noronha=<-02>2
  North_Dakota/Beulah=CST6CDT,M3.2.0,M11.1.0 North_Dakota/Center North_Dakota/New_Salem Nuuk=<-02>2 Ojinaga=CST6CDT,M3.2.0,M11.1.0 Panama=EST5
  Pangnirtung=EST5EDT,M3.2.0,M11.1.0 Paramaribo=<-03>3 Phoenix=MST7 Port-au-Prince=EST5EDT,M3.2.0,M11.1.0 Port_of_Spain=AST4 Porto_Velho=<-04>4 Puerto_Rico=AST4
  Punta_Arenas=<-03>3 Rainy_River=CST6CDT,M3.2.0,M11.1.0 Rankin_Inlet Recife=<-03>3 Regina=CST6 Resolute=CST6CDT,M3.2.0,M11.1.0 Rio_Branco=<-05>5
  Santarem=<-03>3 Santiago=<-04>4<-03>,M9.1.6/24,M4.1.6/24 Santo_Domingo=AST4 Sao_Paulo=<-03>3 Scoresbysund=<-01>1<+00>,M3.5.0/0,M10.5.0/1
  Sitka=AKST9AKDT,M3.2.0,M11.1.0 St_Barthelemy=AST4 St_Johns=NST3:30NDT,M3.2.0,M11.1.0 St_Kitts=AST4 St_Lucia St_Thomas St_Vincent Swift_Current=CST6
  Tegucigalpa Thule=AST4ADT,M3.2.0,M11.1.0 Thunder_Bay=EST5EDT,M3.2.0,M11.1.0 Tijuana=PST8PDT,M3.2.0,M11.1.0 Toronto=EST5EDT,M3.2.0,M11.1.0 Tortola=AST4
  Vancouver=PST8PDT,M3.2.0,M11.1.0 Whitehorse=MST7 Winnipeg=CST6CDT,M3.2.0,M11.1.0 Yakutat=AKST9AKDT,M3.2.0,M11.1.0 Yellowknife=MST7MDT,M3.2.0,M11.1.0`,
  Antarctica: `
  Casey=<+11>-11 Davis=<+07>-7 DumontDUrville=<+10>-10 Macquarie=AEST-10AEDT,M10.1.0,M4.1.0/3 Mawson=<+05>-5 McMurdo=NZST-12NZDT,M9.5.0,M4.1.0/3 Palmer=<-03>3
  Rothera Syowa=<+03>-3 Troll=<+00>0<+02>-2,M3.5.0/1,M10.5.0/3 Vostok=<+06>-6`,
  Arctic: 'Longyearbyen=CET-1CEST,M3.5.0,M10.5.0/3',
  Asia: `
  Aden=<+03>-3 Almaty=<+06>-6 Amman=<+03>-3 Anadyr=<+12>-12 Aqtau=<+05>-5 Aqtobe Ashgabat Atyrau Baghdad=<+03>-3 Bahrain Baku=<+04>-4 Bangkok=<+07>-7 Barnaul
  Beirut=EET-2EEST,M3.5.0/0,M10.5.0/0 Bishkek=<+06>-6 Brunei=<+08>-8 Chita=<+09>-9 Choibalsan=<+08>-8 Colombo=<+0530>-5:30 Damascus=<+03>-3 Dhaka=<+06>-6
  Dili=<+09>-9 Dubai=<+04>-4 Dushanbe=<+05>-5 Famagusta=EET-2EEST,M3.5.0/3,M10.5.0/4 Gaza=EET-2EEST,M3.4.4/50,M10.4.4/50 Hebron Ho_Chi_Minh=<+07>-7
  Hong_Kong=HKT-8 Hovd=<+07>-7 Irkutsk=<+08>-8 Jakarta=WIB-7 Jayapura=WIT-9 Jerusalem=IST-2IDT,M3.4.4/26,M10.5.0 Kabul=<+0430>-4:30 Kamchatka=<+12>-12
  Karachi=PKT-5 Kathmandu=<+0545>-5:45 Khandyga=<+09>-9 Kolkata=IST-5:30 Krasnoyarsk=<+07>-7 Kuala_Lumpur=<+08>-8 Kuching Kuwait=<+03>-3 Macau=CST-8
  Magadan=<+11>-11 Makassar=WITA-8 Manila=PST-8 Muscat=<+04>-4 Nicosia=EET-2EEST,M3.5.0/3,M10.5.0/4 Novokuznetsk=<+07>-7 Novosibirsk Omsk=<+06>-6 Oral=<+05>-5
  Phnom_Penh=<+07>-7 Pontianak=WIB-7 Pyongyang=KST-9 Qatar=<+03>-3 Qyzylorda=<+05>-5 Riyadh=<+03>-3 Sakhalin=<+11>-11 Samarkand=<+05>-5 Seoul=KST-9
  Shanghai=CST-8 Singapore=<+08>-8 Srednekolymsk=<+11>-11 Taipei=CST-8 Tashkent=<+05>-5 Tbilisi=<+04>-4 Tehran=<+0330>-3:30 Thimphu=<+06>-6 Tokyo=JST-9
  Tomsk=<+07>-7 Ulaanbaatar=<+08>-8 Urumqi=<+06>-6 Ust-Nera=<+10>-10 Vientiane=<+07>-7 Vladivostok=<+10>-10 Yakutsk=<+09>-9 Yangon=<+0630>-6:30
  Yekaterinburg=<+05>-5 Yerevan=<+04>-4`,
  Atlantic: `
  Azores=<-01>1<+00>,M3.5.0/0,M10.5.0/1 Bermuda=AST4ADT,M3.2.0,M11.1.0 Canary=WET0WEST,M3.5.0/1,M10.5.0 Cape_Verde=<-01>1 Faroe=WET0WEST,M3.5.0/1,M10.5.0
  Madeira Reykjavik=GMT0 South_Georgia=<-02>2 St_Helena=GMT0 Stanley=<-03>3`,
  Australia: `
  Adelaide=ACST-9:30ACDT,M10.1.0,M4.1.0/3 Brisbane=AEST-10 Broken_Hill=ACST-9:30ACDT,M10.1.0,M4.1.0/3 Currie=AEST-10AEDT,M10.1.0,M4.1.0/3 Darwin=ACST-9:30
  Eucla=<+0845>-8:45 Hobart=AEST-10AEDT,M10.1.0,M4.1.0/3 Lindeman=AEST-10 Lord_Howe=<+1030>-10:30<+11>-11,M10.1.0,M4.1.0 Melbourne=AEST-10AEDT,M10.1.0,M4.1.0/3
  Perth=AWST-8 Sydney=AEST-10AEDT,M10.1.0,M4.1.0/3`,
  Etc: `
  GMT=GMT0 GMT+0 GMT+1=<-01>1 GMT+10=<-10>10 GMT+11=<-11>11 GMT+12=<-12>12 GMT+2=<-02>2 GMT+3=<-03>3 GMT+4=<-04>4 GMT+5=<-05>5 GMT+6=<-06>6 GMT+7=<-07>7
  GMT+8=<-08>8 GMT+9=<-09>9 GMT-0=GMT0 GMT-1=<+01>-1 GMT-10=<+10>-10 GMT-11=<+11>-11 GMT-12=<+12>-12 GMT-13=<+13>-13 GMT-14=<+14>-14 GMT-2=<+02>-2 GMT-3=<+03>-3
  GMT-4=<+04>-4 GMT-5=<+05>-5 GMT-6=<+06>-6 GMT-7=<+07>-7 GMT-8=<+08>-8 GMT-9=<+09>-9 GMT0=GMT0 Greenwich UCT=UTC0 UTC Universal Zulu`,
  Europe: `
  Amsterdam=CET-1CEST,M3.5.0,M10.5.0/3 Andorra Astrakhan=<+04>-4 Athens=EET-2EEST,M3.5.0/3,M10.5.0/4 Belgrade=CET-1CEST,M3.5.0,M10.5.0/3 Berlin Bratislava
  Brussels Bucharest=EET-2EEST,M3.5.0/3,M10.5.0/4 Budapest=CET-1CEST,M3.5.0,M10.5.0/3 Busingen Chisinau=EET-2EEST,M3.5.0,M10.5.0/3
  Copenhagen=CET-1CEST,M3.5.0,M10.5.0/3 Dublin=IST-1GMT0,M10.5.0,M3.5.0/1 Gibraltar=CET-1CEST,M3.5.0,M10.5.0/3 Guernsey=GMT0BST,M3.5.0/1,M10.5.0
  Helsinki=EET-2EEST,M3.5.0/3,M10.5.0/4 Isle_of_Man=GMT0BST,M3.5.0/1,M10.5.0 Istanbul=<+03>-3 Jersey=GMT0BST,M3.5.0/1,M10.5.0 Kaliningrad=EET-2
  Kyiv=EET-2EEST,M3.5.0/3,M10.5.0/4 Kirov=<+03>-3 Lisbon=WET0WEST,M3.5.0/1,M10.5.0 Ljubljana=CET-1CEST,M3.5.0,M10.5.0/3 London=GMT0BST,M3.5.0/1,M10.5.0
  Luxembourg=CET-1CEST,M3.5.0,M10.5.0/3 Madrid Malta Mariehamn=EET-2EEST,M3.5.0/3,M10.5.0/4 Minsk=<+03>-3 Monaco=CET-1CEST,M3.5.0,M10.5.0/3 Moscow=MSK-3
  Oslo=CET-1CEST,M3.5.0,M10.5.0/3 Paris Podgorica Prague Riga=EET-2EEST,M3.5.0/3,M10.5.0/4 Rome=CET-1CEST,M3.5.0,M10.5.0/3 Samara=<+04>-4
  San_Marino=CET-1CEST,M3.5.0,M10.5.0/3 Sarajevo Saratov=<+04>-4 Simferopol=MSK-3 Skopje=CET-1CEST,M3.5.0,M10.5.0/3 Sofia=EET-2EEST,M3.5.0/3,M10.5.0/4
  Stockholm=CET-1CEST,M3.5.0,M10.5.0/3 Tallinn=EET-2EEST,M3.5.0/3,M10.5.0/4 Tirane=CET-1CEST,M3.5.0,M10.5.0/3 Ulyanovsk=<+04>-4
  Uzhgorod=EET-2EEST,M3.5.0/3,M10.5.0/4 Vaduz=CET-1CEST,M3.5.0,M10.5.0/3 Vatican Vienna Vilnius=EET-2EEST,M3.5.0/3,M10.5.0/4 Volgograd=<+03>-3
  Warsaw=CET-1CEST,M3.5.0,M10.5.0/3 Zagreb Zaporozhye=EET-2EEST,M3.5.0/3,M10.5.0/4 Zurich=CET-1CEST,M3.5.0,M10.5.0/3`,
  Indian: `
  Antananarivo=EAT-3 Chagos=<+06>-6 Christmas=<+07>-7 Cocos=<+0630>-6:30 Comoro=EAT-3 Kerguelen=<+05>-5 Mahe=<+04>-4 Maldives=<+05>-5 Mauritius=<+04>-4
  Mayotte=EAT-3 Reunion=<+04>-4`,
  Pacific: `
  Apia=<+13>-13 Auckland=NZST-12NZDT,M9.5.0,M4.1.0/3 Bougainville=<+11>-11 Chatham=<+1245>-12:45<+1345>,M9.5.0/2:45,M4.1.0/3:45 Chuuk=<+10>-10
  Easter=<-06>6<-05>,M9.1.6/22,M4.1.6/22 Efate=<+11>-11 Enderbury=<+13>-13 Fakaofo Fiji=<+12>-12 Funafuti Galapagos=<-06>6 Gambier=<-09>9 Guadalcanal=<+11>-11
  Guam=ChST-10 Honolulu=HST10 Kiritimati=<+14>-14 Kosrae=<+11>-11 Kwajalein=<+12>-12 Majuro Marquesas=<-0930>9:30 Midway=SST11 Nauru=<+12>-12 Niue=<-11>11
  Norfolk=<+11>-11<+12>,M10.1.0,M4.1.0/3 Noumea=<+11>-11 Pago_Pago=SST11 Palau=<+09>-9 Pitcairn=<-08>8 Pohnpei=<+11>-11 Port_Moresby=<+10>-10 Rarotonga=<-10>10
  Saipan=ChST-10 Tahiti=<-10>10 Tarawa=<+12>-12 Tongatapu=<+13>-13 Wake=<+12>-12 Wallis`,
};

// Rules that have changed since then, from tzdata 2026f (B99). Nuuk, Godthab and Scoresbysund change on the last Sunday in March at
// "-1" o'clock; the thermostat's C library reads hours without a sign, so the same moment stands here as 71 hours after the start
// of the fourth Thursday.
const NEWER_RULES = {
  'Africa/Cairo': 'EET-2EEST,M4.5.5/0,M10.5.4/24', 'Africa/Casablanca': '<+00>0', 'Africa/El_Aaiun': '<+00>0',
  'America/Asuncion': '<-03>3', 'America/Edmonton': 'CST6', 'America/Godthab': '<-02>2<-01>,M3.4.4/71,M10.5.0/0', 'America/Inuvik': 'CST6',
  'America/Nuuk': '<-02>2<-01>,M3.4.4/71,M10.5.0/0', 'America/Rainy_River': 'EST5', 'America/Scoresbysund': '<-02>2<-01>,M3.4.4/71,M10.5.0/0',
  'America/Vancouver': 'MST7', 'America/Winnipeg': 'EST5', 'America/Yellowknife': 'CST6', 'Antarctica/Casey': '<+08>-8', 'Antarctica/Vostok': '<+05>-5',
  'Asia/Almaty': '<+05>-5', 'Europe/Chisinau': 'EET-2EEST,M3.5.0/3,M10.5.0/4', 'Europe/Kirov': 'MSK-3', 'Europe/Volgograd': 'MSK-3',
};

/** [{ name: 'Africa/Abidjan', rule: 'GMT0' }, ...] */
export function timeZones() {
  let rule;
  return Object.entries(REGIONS).flatMap(([region, cities]) => cities.trim().split(/\s+/).map(entry => {
    const [city, ownRule = rule] = entry.split('=');
    rule = ownRule;
    const name = `${region}/${city}`;
    return { name, rule: (FIXES.currentTimeZones && NEWER_RULES[name]) || rule };
  }));
}
