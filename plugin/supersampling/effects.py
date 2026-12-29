"""Build the in-memory insert with BetterMTX's own QB encoder."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import menu_settings as qb

output = []

items = next(items for page, _, _, items in qb.PAGES if page == 'effects')
assert len(items) + 2 <= 7, 'Effects needs two free rows before Done'
page = qb.items_def('mtxe_items_effects', items)

def emit(name, data):
    output.append('constexpr BYTE %s[] = {%s};' % (name, ','.join(map(str, data))))


def option(index, title, key, command, labels):
    array = 'mtx_ss_' + key
    qb.OPTION_LISTS[array] = labels
    row = qb.option_item(index, title, array, array)
    for old, new in [('MTXE_GetOption', command + 'Read'), ('MTXE_SetOption', command + 'Write')]:
        assert row.count(qb.N(old)) == 1
        row = row.replace(qb.N(old), qb.N(new))
    for direction in ('pad_left_script', 'pad_right_script'):
        row = row.replace(qb.kv(direction, qb.N('motox_array_option_update')),
                          qb.kv(direction, qb.N(command + 'Change')))
    emit(key + 'List', qb.list_def(array, labels))
    emit(key + 'Row', row)


# Keep the existing menu alive. Re-read the sharpening row after switching scale.
N, kv, eol = qb.N, qb.kv, qb.EOL
update = N('motox_array_option_update') + b'\x2c' + eol
handlers = qb.SCRIPT + N('MTXSSChange') + eol + update
handlers += qb.IF + N('MTXSSNeedsWindow') + eol
handlers += N('MTXE_SetOption') + kv('mtxe_opt', N('window_mode')) + kv('value', qb.I(1)) + eol
handlers += qb.ENDIF + eol
handlers += N('RunScriptOnScreenElement') + kv('id', N('MotoxVmenuItem%d' % (len(items) + 2)))
handlers += N('motox_array_option_update') + kv('params', qb.struct_(kv('mtxe_opt', N('mtx_ss_sharp')))) + eol
handlers += qb.ENDSCRIPT + eol
handlers += qb.SCRIPT + N('MTXSharpChange') + eol
handlers += qb.IF + N('MTXSharpEnabled') + eol + update + qb.ENDIF + eol + qb.ENDSCRIPT + eol
emit('handlers', handlers)

emit('effects', page)
option(len(items) + 1, 'Supersampling', 'scale', 'MTXSS', ['Off', '2x', '3x', '4x'])
option(len(items) + 2, 'Sharpening', 'sharp', 'MTXSharp', ['Off'] + [f'{v}%' for v in range(10, 101, 10)])
output.append('constexpr size_t beforeDone = %d;' % page.index(qb.done_item()))

Path(sys.argv[1]).write_text('\n'.join(output) + '\n', encoding='ascii')
