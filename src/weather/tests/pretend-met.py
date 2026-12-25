#!/usr/bin/env python3
# A pretend MET Norway, MeteoAlarm and National Weather Service for testing
# zirah-weather-fetch (test disks and build folders only; nothing here goes
# online). Made-up weather, close to the design's boards: rain in Oslo with a
# yellow wind warning, sun in Lisbon, a cloudy night in New York with a coastal
# flood statement, a clear night in Tokyo.
#
#   pretend-met.py PORT LOGFILE
#
# The fetcher sends every request here with ZIRAH_WEATHER_SERVER=http://127.0.0.1:PORT
# (paths are /<host>/<path>). Every request is logged as one JSON line: path,
# query, User-Agent, If-Modified-Since, the answer's status. GET /control/mode?m=MODE
# switches: normal, slow (429 for MET), down (500), silent (drops connections), delay (6 s per answer).
import datetime as dt
import email.utils
import http.server
import json
import math
import sys
import urllib.parse

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
LOG = sys.argv[2] if len(sys.argv) > 2 else '/tmp/pretend-met.log'
MODE = {'m': 'normal'}

PLACES = [  # lat, lon, base temperature, weather
    (59.91, 10.75, 3, 'oslo'), (38.72, -9.14, 15, 'lisbon'), (40.71, -74.01, 3, 'newyork'), (35.69, 139.69, 9, 'tokyo')]


def near(lat, lon):
    best = min(PLACES, key=lambda p: (p[0] - lat) ** 2 + (p[1] - lon) ** 2)
    return best if abs(best[0] - lat) < 3 and abs(best[1] - lon) < 3 else (lat, lon, round(25 - abs(lat) * 0.4), 'other')


def iso(t):
    return t.strftime('%Y-%m-%dT%H:%M:%SZ')


def http_date(t):
    return email.utils.format_datetime(t.replace(tzinfo=dt.timezone.utc), usegmt=True)


def oslo_hour(h):
    # rain until early afternoon, dry, rain again in the night (the board's Oslo)
    r = [0.4, 0.3, 0.2, 0, 0, 0, 0, 0, 0, 0.1, 0.6, 0.9, 1.1, 0.8, 0.5, 0.3, 0.1, 0, 0, 0, 0, 0, 0, 0]
    pct = [90, 80, 60, 30, 20, 10, 10, 15, 30, 60, 85, 90, 90, 85, 70, 55, 40, 20, 15, 10, 10, 10, 10, 10]
    temp = [3, 3, 4, 4, 4, 3, 3, 2, 2, 2, 2, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 2, 2]
    wind = [5, 6, 6, 5, 5, 4, 4, 5, 6, 7, 8, 9, 9, 8, 8, 7, 6, 6, 5, 5, 4, 4, 4, 4]
    gust = [9, 10, 10, 9, 9, 8, 8, 9, 11, 12, 13, 14, 14, 13, 12, 11, 10, 10, 9, 9, 8, 8, 8, 8]
    d = [225, 225, 230, 230, 235, 235, 240, 240, 245, 250, 250, 255, 260, 260, 265, 270, 270, 270, 275, 275, 280, 280, 280, 280]
    i = h % 24
    return r[i], pct[i], temp[i], wind[i], gust[i], d[i]


def symbol(kind, night):
    s = '_night' if night else '_day'
    return {'rain': 'lightrain', 'heavy': 'rain', 'cloud': 'cloudy', 'partly': 'partlycloudy' + s, 'sun': 'clearsky' + s,
            'fair': 'fair' + s, 'snow': 'lightsnow', 'fog': 'fog'}[kind]


def sun_up(lat, lon, t):
    doy = t.timetuple().tm_yday
    hour = t.hour + t.minute / 60
    g = 2 * math.pi / 365 * (doy - 1 + (hour - 12) / 24)
    eq = 229.18 * (0.000075 + 0.001868 * math.cos(g) - 0.032077 * math.sin(g) - 0.014615 * math.cos(2 * g) - 0.040849 * math.sin(2 * g))
    decl = 0.006918 - 0.399912 * math.cos(g) + 0.070257 * math.sin(g) - 0.006758 * math.cos(2 * g) + 0.000907 * math.sin(2 * g)
    ha = math.radians((hour * 60 + eq + 4 * lon) / 4 - 180)
    cz = math.sin(math.radians(lat)) * math.sin(decl) + math.cos(math.radians(lat)) * math.cos(decl) * math.cos(ha)
    return math.degrees(math.acos(max(-1, min(1, cz)))) < 90.833


def step(place, t, k):
    lat, lon, base, name = place
    night = not sun_up(lat, lon, t)
    day = k // 24
    if name == 'oslo':
        mm, pct, temp, wind, gust, d = oslo_hour(k) if day < 1 else (0, 10, base - 2 - (day % 4), 3 + day % 3, 6 + day % 4, 300)
        if day in (2,):
            mm, pct = 0.4, 80
        # the gale of the warning (tomorrow 17:00 UTC to 05:00), as atom() says
        first = (dt.datetime.now(dt.timezone.utc).replace(tzinfo=None) + dt.timedelta(days=1)).replace(hour=17, minute=0, second=0, microsecond=0)
        if first <= t < first + dt.timedelta(hours=12):
            h = int((t - first).total_seconds() // 3600)
            wind, gust = 10 + min(h, 12 - h) // 2, 15 + min(h, 12 - h)
        kind = 'rain' if mm >= 0.1 else ('cloud' if pct > 40 else ('partly' if not night else 'fair'))
        if day == 6:
            kind, mm, pct, temp = 'snow', 0.3, 60, -3
    elif name == 'lisbon':
        mm, pct, temp, wind, gust, d = 0, 5, base + 3 * math.sin((t.hour - 9) / 24 * 2 * math.pi), 4, 7, 320
        kind = 'sun' if not night else 'fair'
    elif name == 'newyork':
        mm, pct, temp, wind, gust, d = 0, 15, base + 3 * math.sin((t.hour - 14) / 24 * 2 * math.pi), 5, 9, 200
        kind = 'partly'
    elif name == 'tokyo':
        mm, pct, temp, wind, gust, d = 0, 5, base + 3 * math.sin((t.hour - 4) / 24 * 2 * math.pi), 3, 5, 40
        kind = 'sun'
    else:
        mm, pct, temp, wind, gust, d = 0, 20, base, 4, 7, 270
        kind = 'partly'
    return dict(mm=round(mm, 1), pct=pct, temp=round(temp, 1), wind=wind, gust=gust, dir=d, kind=kind, night=night)


def forecast(lat, lon, now):
    place = near(lat, lon)
    start = now.replace(minute=0, second=0, microsecond=0)
    series = []
    for k in range(0, 60):
        t = start + dt.timedelta(hours=k)
        s = step(place, t, k)
        six = [step(place, t + dt.timedelta(hours=j), k + j) for j in range(6)]
        series.append({'time': iso(t), 'data': {
            'instant': {'details': {'air_pressure_at_sea_level': round(1009 - k * 0.15, 1), 'air_temperature': s['temp'],
                                    'apparent_air_temperature': round(s['temp'] - (s['wind'] > 3) * 3.5, 1), 'cloud_area_fraction': 90 if s['kind'] in ('rain', 'cloud') else 20,
                                    'dew_point_temperature': round(s['temp'] - 2, 1), 'relative_humidity': 87, 'ultraviolet_index_clear_sky': 0.0 if s['night'] else 0.4,
                                    'wind_from_direction': s['dir'], 'wind_speed': s['wind'], 'wind_speed_of_gust': s['gust']}},
            'next_1_hours': {'summary': {'symbol_code': symbol(s['kind'], s['night'])}, 'details': {'precipitation_amount': s['mm'], 'probability_of_precipitation': s['pct'], 'probability_of_thunder': 0}},
            'next_6_hours': {'summary': {'symbol_code': symbol(six[2]['kind'], six[2]['night'])}, 'details': {
                'air_temperature_max': max(x['temp'] for x in six), 'air_temperature_min': min(x['temp'] for x in six),
                'precipitation_amount': round(sum(x['mm'] for x in six), 1), 'probability_of_precipitation': max(x['pct'] for x in six)}},
            'next_12_hours': {'summary': {'symbol_code': symbol(s['kind'], False)}, 'details': {'probability_of_precipitation': s['pct']}}}})
    t = start + dt.timedelta(hours=60)
    t = t.replace(hour=(t.hour // 6) * 6)
    k = 60
    while t < start + dt.timedelta(days=9, hours=12):
        s = step(place, t + dt.timedelta(hours=3), k + 3)
        hi = s['temp'] + 2
        lo = s['temp'] - 2
        series.append({'time': iso(t), 'data': {
            'instant': {'details': {'air_pressure_at_sea_level': 1012, 'air_temperature': s['temp'], 'wind_from_direction': s['dir'], 'wind_speed': s['wind'],
                                    'relative_humidity': 80, 'dew_point_temperature': s['temp'] - 3, 'cloud_area_fraction': 50}},
            'next_6_hours': {'summary': {'symbol_code': symbol(s['kind'], False)}, 'details': {
                'air_temperature_max': hi, 'air_temperature_min': lo, 'precipitation_amount': round(s['mm'] * 6, 1), 'probability_of_precipitation': s['pct']}}}})
        t += dt.timedelta(hours=6)
        k += 6
    series.append({'time': iso(t), 'data': {'instant': {'details': {'air_temperature': 0.5, 'wind_speed': 2}}}})
    return {'type': 'Feature', 'geometry': {'type': 'Point', 'coordinates': [lon, lat]},
            'properties': {'meta': {'updated_at': iso(start - dt.timedelta(minutes=40)), 'units': {}}, 'timeseries': series}}


def nowcast(lat, lon, now):
    t0 = now.replace(second=0, microsecond=0)
    t0 -= dt.timedelta(minutes=t0.minute % 5)
    rates = [0.6, 0.7, 0.6, 0.5, 0.5, 0.4, 0.4, 0.3, 0.3, 0.2, 0.1, 0.05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    ts = [{'time': iso(t0 + dt.timedelta(minutes=5 * i)), 'data': {'instant': {'details': {'precipitation_rate': r, 'air_temperature': 3}}}} for i, r in enumerate(rates)]
    nordic = 54 < lat < 72 and 4 < lon < 32
    return {'type': 'Feature', 'properties': {'meta': {'updated_at': iso(t0), 'radar_coverage': 'ok' if nordic else 'no coverage'}, 'timeseries': ts}}


def oslo_polygon():
    return '60.3,10.2 60.3,11.4 59.5,11.4 59.5,10.2 60.3,10.2'


def atom(country, now):
    entries = ''
    if country == 'norway':
        onset = (now + dt.timedelta(days=1)).replace(hour=17, minute=0, second=0, microsecond=0)
        end = onset + dt.timedelta(hours=12)
        entries += f'''
  <entry>
    <cap:polygon>{oslo_polygon()}</cap:polygon>
    <link title="Oslo and Akershus coast" href="https://meteoalarm.org?polygon=0001-oslo,1,0,0" hreflang="en"/>
    <cap:areaDesc>Oslo and Akershus coast</cap:areaDesc>
    <cap:event>Wind</cap:event>
    <cap:sent>{iso(now - dt.timedelta(hours=2))}</cap:sent>
    <cap:expires>{iso(end)}</cap:expires>
    <cap:onset>{iso(onset)}</cap:onset>
    <cap:severity>Moderate</cap:severity>
    <cap:message_type>Alert</cap:message_type>
    <cap:status>Actual</cap:status>
    <cap:identifier>2.49.0.1.578.0.TEST.0001</cap:identifier>
    <link type="application/cap+xml" href="https://feeds.meteoalarm.org/api/v1/warnings/feeds-norway/0001-oslo"/>
    <link title="Norway" rel="related" href="https://meteoalarm.org?region=NO" hreflang="en"/>
    <published>{iso(now - dt.timedelta(hours=2))}</published>
    <title>Yellow Wind Warning issued for Norway - Oslo and Akershus coast</title>
  </entry>
  <entry>
    <cap:polygon>69.0,15.0 69.0,20.0 68.0,20.0 68.0,15.0 69.0,15.0</cap:polygon>
    <cap:areaDesc>Parts of Troms</cap:areaDesc>
    <cap:event>Gale</cap:event>
    <cap:sent>{iso(now)}</cap:sent><cap:expires>{iso(now + dt.timedelta(days=1))}</cap:expires><cap:onset>{iso(now)}</cap:onset>
    <cap:severity>Severe</cap:severity><cap:message_type>Alert</cap:message_type>
    <cap:identifier>2.49.0.1.578.0.TEST.0002</cap:identifier>
    <link type="application/cap+xml" href="https://feeds.meteoalarm.org/api/v1/warnings/feeds-norway/0002-troms"/>
    <title>Orange Wind Warning issued for Norway - Parts of Troms</title>
  </entry>'''
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:cap="urn:oasis:names:tc:emergency:cap:1.2">
  <id>tag:meteoalarm.org,2021-02-19:TEST</id><title>MeteoAlarm (pretend)</title><updated>{iso(now)}</updated>{entries}
</feed>
'''


def cap(ident):
    return '''<?xml version="1.0" encoding="utf-8"?>
<alert xmlns="urn:oasis:names:tc:emergency:cap:1.2">
  <identifier>2.49.0.1.578.0.TEST.0001</identifier><sender>meteorologi@met.no</sender><status>Actual</status><msgType>Alert</msgType>
  <info><language>no</language><event>Vind</event><headline>Kuling, gult nivå</headline><description>Vindkast opptil 22 m/s.</description><senderName>Meteorologisk Institutt</senderName></info>
  <info><language>en-GB</language><event>Strong wind</event><headline>Strong wind, yellow level, Oslo and Akershus coast</headline>
    <description>Gusts up to 22 m/s along the coast, less inland.</description>
    <instruction>Loose things outdoors may blow about; some ferries may not sail.</instruction>
    <senderName>MET Norway</senderName><web>https://www.met.no</web>
    <area><areaDesc>Oslo and Akershus coast</areaDesc><polygon>60.3,10.2 60.3,11.4 59.5,11.4 59.5,10.2 60.3,10.2</polygon></area></info>
</alert>
'''


def nws(state, now):
    feats = []
    if state == 'NY':
        feats.append({'id': 'urn:oid:TEST.1', 'type': 'Feature', 'geometry': None, 'properties': {
            'id': 'urn:oid:TEST.1', 'areaDesc': 'Hudson; Eastern Bergen; Kings (Brooklyn); Richmond (Staten Is.)',
            'affectedZones': ['https://api.weather.gov/zones/forecast/NYZ075', 'https://api.weather.gov/zones/forecast/NJZ006'],
            'sent': iso(now), 'effective': iso(now), 'onset': iso(now + dt.timedelta(hours=10)), 'expires': iso(now + dt.timedelta(hours=30)),
            'ends': iso(now + dt.timedelta(hours=30)), 'status': 'Actual', 'messageType': 'Alert', 'severity': 'Minor', 'event': 'Coastal Flood Statement',
            'senderName': 'NWS Upton NY', 'headline': 'Coastal Flood Statement by NWS Upton NY', 'description': '* WHAT...Up to half a foot of water near the shore.',
            'instruction': 'Do not drive through flooded roadways.'}})
    return {'type': 'FeatureCollection', 'features': feats}


def zone(path):
    # NYZ075 (Brooklyn, pretend) covers lower Manhattan too, so New York City's centre is inside
    if path.endswith('NYZ075'):
        coords = [[[-74.10, 40.55], [-73.85, 40.55], [-73.85, 40.76], [-74.10, 40.76], [-74.10, 40.55]]]
    else:
        coords = [[[-74.30, 40.70], [-74.15, 40.70], [-74.15, 40.95], [-74.30, 40.95], [-74.30, 40.70]]]
    return {'type': 'Feature', 'geometry': {'type': 'Polygon', 'coordinates': coords}, 'properties': {'id': path.rsplit('/', 1)[-1]}}


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def answer(self, status, body=b'', ctype='application/json', headers=None):
        # MET Norway answers gzip when asked, as the real one does
        if body and 'gzip' in (self.headers.get('Accept-Encoding') or '') and urllib.parse.urlparse(self.path).path.startswith('/api.met.no/'):
            import gzip
            body = gzip.compress(body)
            headers = dict(headers or {}, **{'Content-Encoding': 'gzip'})
        self.send_response(status)
        self.send_header('Content-Type', ctype)
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        if body:
            self.wfile.write(body)
        u = urllib.parse.urlparse(self.path)
        with open(LOG, 'a') as f:
            f.write(json.dumps({'path': u.path, 'query': u.query, 'ua': self.headers.get('User-Agent', ''),
                                'ims': self.headers.get('If-Modified-Since', ''), 'status': status}) + '\n')

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        now = dt.datetime.now(dt.timezone.utc).replace(tzinfo=None)
        if u.path == '/control/mode':
            MODE['m'] = q.get('m', 'normal')
            return self.answer(200, b'ok', 'text/plain')
        if MODE['m'] == 'silent':
            self.close_connection = True
            return
        if MODE['m'] == 'delay':      # time to look at the fetcher while it waits (walls tests)
            import time
            time.sleep(6)
        if u.path.startswith('/api.met.no/'):
            if MODE['m'] == 'slow':
                return self.answer(429, b'', headers={'Retry-After': '600'})
            if MODE['m'] == 'down':
                return self.answer(500)
            lat, lon = float(q.get('lat', 0)), float(q.get('lon', 0))
            if len(q.get('lat', '').split('.')[-1]) > 4:
                return self.answer(403)
            # one model run an hour: Last-Modified is the hour's start
            run = now.replace(minute=0, second=0, microsecond=0)
            ims = self.headers.get('If-Modified-Since')
            exp = {'Expires': http_date(now + dt.timedelta(minutes=30)), 'Last-Modified': http_date(run)}
            if ims:
                try:
                    if email.utils.parsedate_to_datetime(ims).replace(tzinfo=None) >= run:
                        return self.answer(304, headers=exp)
                except Exception:
                    pass
            if u.path.endswith('/locationforecast/2.0/complete'):
                return self.answer(200, json.dumps(forecast(lat, lon, now)).encode(), headers=exp)
            if u.path.endswith('/nowcast/2.0/complete'):
                exp['Expires'] = http_date(now + dt.timedelta(minutes=5))
                return self.answer(200, json.dumps(nowcast(lat, lon, now)).encode(), headers=exp)
            return self.answer(404)
        # MeteoAlarm refuses an Accept without */* (406), as the real one does since December 2026
        if u.path.startswith('/feeds.meteoalarm.org/') and '*/*' not in (self.headers.get('Accept') or '*/*'):
            return self.answer(406, b'Not Acceptable', 'text/html')
        if u.path.startswith('/feeds.meteoalarm.org/feeds/meteoalarm-legacy-atom-'):
            country = u.path.rsplit('-', 1)[-1]
            return self.answer(200, atom(country, now).encode(), 'application/atom+xml')
        if u.path.startswith('/feeds.meteoalarm.org/api/v1/warnings/'):
            return self.answer(200, cap(u.path).encode(), 'application/cap+xml')
        if u.path == '/api.weather.gov/alerts/active':
            return self.answer(200, json.dumps(nws(q.get('area', ''), now)).encode(), 'application/geo+json')
        if u.path.startswith('/api.weather.gov/zones/'):
            return self.answer(200, json.dumps(zone(u.path)).encode(), 'application/geo+json')
        return self.answer(404)


if __name__ == '__main__':
    http.server.ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
