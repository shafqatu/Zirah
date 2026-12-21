#!/usr/bin/env python3
"""make-apparmor.py CATALOG_DIR OUT: one AppArmor profile per web app in the catalog, plus
zirah.site.own for sites people make themselves (they share one folder and one wall).
Run when the catalog changes; the output is mkosi/mkosi.extra/etc/apparmor.d/zirah.sites."""
import json, os, sys

cat, out = sys.argv[1], sys.argv[2]
apps = sorted((json.load(open(os.path.join(cat, f))) for f in os.listdir(cat) if f.endswith('.json')), key=lambda a: a['order'])
lines = ['# Zirah web apps: one wall per app (made by src/sites/make-apparmor.py from src/sites/catalog;',
         '# edit those, not this file). zirah-site starts each app with aa-exec -p zirah.site.<id>.',
         '# The common rules are abstractions/zirah-site.', '', 'abi <abi/4.0>,', 'include <tunables/global>', '']

def profile(name, folder, needs, note):
    lines.append('# ' + note)
    lines.append('profile %s flags=(attach_disconnected) {' % name)
    lines.append('  include <abstractions/zirah-site>')
    lines.append('  owner @{HOME}/.local/share/zirah/sites/%s/ rw,' % folder)
    lines.append('  owner @{HOME}/.local/share/zirah/sites/%s/** rwklm,' % folder)
    if 'protectedVideo' in needs:
        lines.append("  # Google's video module, one copy for all web apps (read only)")
        lines.append('  owner @{HOME}/.local/share/zirah/widevine/ r,')
        lines.append('  owner @{HOME}/.local/share/zirah/widevine/** rm,')
    if 'camera' in needs:
        lines.append('  # The camera for calls')
        lines.append('  /dev/video* rw,')
        lines.append('  @{sys}/class/video4linux/{,**} r,')
    if 'files' in needs:
        lines.append('  # Attachments: your files, read only (until Zirah has its own file chooser), and Downloads')
        lines.append('  owner @{HOME}/[^.]* r,')
        lines.append('  owner @{HOME}/[^.]*/{,**} r,')
        lines.append('  owner @{HOME}/Downloads/{,**} rwk,')
    lines.append('  include if exists <local/%s>' % name)
    lines.append('}')
    lines.append('')

for a in apps:
    profile('zirah.site.' + a['id'], a['id'], a.get('needs', []), '%s (%s)' % (a['name'], a['start']))
profile('zirah.site.own', 'own', [], 'Sites people made into apps with Make App (they share this folder)')
open(out, 'w').write('\n'.join(lines))
print(out, len(apps) + 1, 'profiles')
