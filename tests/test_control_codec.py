#!/usr/bin/env python3
"""Host codec coverage for the bounded diagnostic verbs and replies."""
from dataclasses import replace
from pathlib import Path
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import xnu_usb_control as codec


def reply(verb, status='OK', fields='provider=ladder state=idle dgen=1 step=0 rc=0 claims=1 finishes=1 active=0 resources=0 timeouts=0'):
    body = f'SXNU1R 1122334455667788 00000001 {verb} {status} {fields}'.encode()
    return body + f' {zlib.crc32(body):08x}\n'.encode()


def refuses(action):
    try:
        action()
    except codec.ControlError:
        return
    raise AssertionError('invalid diagnostic wire value was accepted')


def main():
    verbs = ('DIAGSTATUS', 'DIAGARM', 'DIAGNEXT', 'DIAGCANCEL', 'DIAGRESET')
    for verb in verbs:
        request = codec.encode_request(verb, 0x1122334455667788, 1)
        parsed = codec.parse_request(request)
        assert parsed.verb == verb and parsed.seq == 1
        decoded = codec.validate_reply(codec.parse_reply(reply(verb)))
        assert decoded.fields['provider'] == 'ladder'
    decoded = codec.validate_reply(codec.parse_reply(reply('DIAGNEXT', 'ERR',
        'provider=ladder state=idle dgen=1 step=0 rc=-1 claims=1 finishes=1 active=0 resources=0 timeouts=0')))
    assert decoded.status == 'ERR' and decoded.fields['rc'] == '-1'

    valid = codec.parse_reply(reply('DIAGSTATUS'))
    for name, value in (
            ('provider', 'rawmem'), ('state', 'unknown'), ('dgen', '-1'),
            ('step', '4294967296'), ('rc', '-2147483649'), ('active', '2'),
            ('resources', '4294967296'), ('claims', '4294967296'), ('finishes', '2'), ('timeouts', '2')):
        refuses(lambda name=name, value=value:
                codec.validate_reply(replace(valid, fields=dict(valid.fields, **{name: value}))))
    refuses(lambda: codec.validate_reply(codec.parse_reply(reply('DIAGSTATUS', 'ERR'))))
    refuses(lambda: codec.validate_reply(replace(valid,
            fields={key: value for key, value in valid.fields.items() if key != 'step'})))

    # The modem's counters ride in their own field. The reply the device sent on 2026-11-19
    # carried it, and the field name was outside the bounded set, so every modem reading was
    # refused by the parser. The reply is replayed here so the field stays accepted.
    device = codec.parse_reply(reply('DIAGSTATUS', 'OK',
        'active=0 claims=0 dgen=0 finishes=0 modem=786432 provider=ladder rc=0 '
        'resources=794368 state=idle step=0 timeouts=0'))
    assert device.fields['modem'] == '786432', 'the modem field must survive the parser'
    # The value is a page-and-value pair in one number, so it is read as a plain number.
    assert int(device.fields['modem']) == 786432, 'the modem field is a number'
    print('PASS diagnostic request/reply codec, fixed fields and numeric bounds')


if __name__ == '__main__':
    main()
