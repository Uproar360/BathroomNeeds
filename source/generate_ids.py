"""Optional. The generated header is included in the package.
Use Python 3 and mmh3 with the reference tables credited in CREDITS.txt.
Pass a directory holding stat_qualifiers.tsv, DrawableList.ini and FragmentList.ini.
"""
from pathlib import Path
import csv
import sys
import mmh3

def joaat(name):
    value = 0
    for ch in name.lower().encode():
        value = (value + ch) & 0xffffffff
        value = (value + (value << 10)) & 0xffffffff
        value ^= value >> 6
    value = (value + (value << 3)) & 0xffffffff
    value ^= value >> 11
    return (value + (value << 15)) & 0xffffffff

def model(name):
    return mmh3.hash64(name.lower(), 0, x64arch=True, signed=False)[0]

assert model('player_story000_00') == 0x6b13b6b43f959856
assert joaat('numconsumed') == 0x358351b9
path=Path(sys.argv[1])
objects=set()
for name in ('DrawableList.ini','FragmentList.ini'):
    objects.update((path/name).read_text(encoding='utf-8-sig').splitlines())

def item_class(name):
    if not name.startswith(('fee_counter_', 'fee_dispenser_', 'fee_vending_', 'fee_meal_',
                            'fee_instant_', 'consumable_')):
        return
    if any(x in name for x in ('_beer_pack_', 'coffee_grounds', '_raw_meat', '_condiment_')):
        return
    if '_food_' in name or name=='consumable_pocket_health_bar_001':
        return 'SNACK' if any(x in name for x in ('candy','chips','fruit','apple','muffin','gumball',
                  'ice_cream','donut','energy_bar','health_bar','appetizer','cake','croissant')) else 'MEAL'
    if '_drink_' in name:
        if any(x in name for x in ('coffee','espresso','latte','cappuccino','cafe','energy_drink')):
            return 'COFFEE'
        if any(x in name for x in ('shake','smoothie')): return 'SHAKE'
        return 'DRINK'

groups={
    'TOILET': ['mint_toilet_01'+letter for letter in 'abcd'] +
              ['mint_toilet_05'+letter for letter in 'abcd'] +
              ['mint_public_toilet_01'+letter for letter in 'abcd'] +
              ['mint_toilet_steel_01a', 'prop_am_toilet_01c','int_hse_3_gfa_bathroom_1_toilet_01',
               'ds01_gas_1_gf_disgusting_toilet_1','ds11_ffd_1_gf_dirty_toilet',
               'bk04_apt1b_staff_sink_toilet_unit','bk04_aptf1b_staff_sink_toilet_unit'],
    'PORTABLE':['prop_am_toilet_portable_01a'],
    'URINAL':['mint_toilet_urinal_01a'],
    'STALL':['mint_toilet_stall_'+n for n in ('01a','02a','03a','04a','04b','05a','06a','08a')] +
            ['mint_toilet_stall_door_'+n for n in ('01a','01b','02a','dn02b_clb_1_01a')],
    'WASH':['mint_shower_01a','mint_wall_shower_01a','prop_am_beach_shower_01a',
            'mint_shower_stall_door_01a_l','mint_shower_stall_door_01a_r','int_hsb1b_bathroom_sink',
            'int_trl_5_gfa_bathroom_sink_1','mint_sink_ky34_hse_01a','prop_am_bathroom_tap_01a'] +
           ['mint_sink_'+n for n in ('01a','01b','02a','03a','03b','03c','03d','04a','04b','04c','05a')]
}
items={}
with (path/'stat_qualifiers.tsv').open(encoding='utf-8') as f:
    for row in csv.DictReader(f,delimiter='\t'):
        n=row['name']
        kind=item_class(n)
        if not kind: continue
        h=joaat(n)
        assert h==int(row['hash'],16)
        items[h]=kind
        items[model(n)]=kind
out=['/* Generated numeric IDs. Sources, credits and changes in CREDITS.txt. */',
     'static const struct { uint64_t id; Serving kind; } products[]={']
single_count=sum(x<=0xffffffff for x in items)
assert single_count*2==len(items)
out.insert(1,'enum { ITEM_COUNTERS=%d };' % single_count)
for key,kind in sorted(items.items()):
    out.append('    {0x%016XULL, %s},' % (key,kind))
out.append('};')
out.append('static const struct { uint64_t key; Fixture kind; } fixtures[]={')
for kind,names in groups.items():
    for n in names:
        assert n in objects,n
        out.append('    {0x%016XULL, %s},' % (model(n),kind))
out.append('};')
out.append('')
Path(__file__).with_name('ids.h').write_text('\n'.join(out))
print(len(items)//2,'consumables', {k:len(v) for k,v in groups.items()})
for s in ('numconsumed','food','drink','charjason','charlucia'): print(s,hex(joaat(s)))
for s in ('mint_toilet_01a','mint_toilet_urinal_01a','prop_am_toilet_portable_01a','mint_shower_01a'):
    print(s,hex(model(s)))
