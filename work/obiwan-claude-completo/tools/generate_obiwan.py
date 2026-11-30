#!/usr/bin/env python3
"""Hash-pinned, isolated Obi-Wan analysis and C generation. Run inside nix develop."""
import argparse,hashlib,json,os,re,shutil,subprocess,sys,time
from pathlib import Path
from ghidra_names import confirmed_function_names
ROOT=Path(__file__).resolve().parents[1]
SDK=Path(os.environ.get('XBOXRECOMP_DIR', ROOT.parent/'xbox-linux/third_party/xboxrecomp'))
WORK=ROOT/'build/obiwan-analysis'
GEN=ROOT/'src/recomp/gen'

# Rounded estimates for the USA disc on the release test machine.
STAGE_ESTIMATES = {'parse': 1, 'disasm': 420, 'identify': 10, 'abi': 7, 'generate': 330}


def install_progress(stage, start, estimate):
    elapsed = int(time.monotonic() - start)
    remaining = estimate - elapsed if elapsed < estimate else -1
    print(f'INSTALL_PROGRESS {stage} {elapsed} {remaining}', flush=True)


def fix_legacy_fences(gen_dir):
    """Keep CPU fence semantics when regenerating with the pinned SDK lifter."""
    intrinsic = {
        b'wbinvd': b'_mm_mfence',
        b'mfence': b'_mm_mfence',
        b'lfence': b'_mm_lfence',
        b'sfence': b'_mm_sfence',
    }
    pattern = re.compile(
        rb'^([ \t]*)(?:RECOMP_UNIMPL\("(wbinvd|mfence|lfence|sfence)", '
        rb'0x[0-9a-fA-F]+u\);(?: /\*[^\r\n]*\*/)?'
        rb'|\(void\)0; /\* (mfence|lfence|sfence): cache/ordering hint, nothing to model \*/)'
        rb'[ \t]*(?=\r?$)', re.MULTILINE
    )

    def replace(match):
        indent, unimplemented, ignored_fence = match.groups()
        mnemonic = unimplemented or ignored_fence
        return indent + intrinsic[mnemonic] + b'(); /* ' + mnemonic + b': host memory ordering */'

    total = 0
    for source in gen_dir.glob('*.c'):
        original = source.read_bytes()
        updated, count = pattern.subn(replace, original)
        if count:
            source.write_bytes(updated)
            total += count
    return total

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--game-dir',type=Path,help='path to the legally obtained extracted game directory')
    ap.add_argument('--ghidra-export',type=Path,help='Ghidra export directory containing functions.json; imports recovered names into generated C')
    options=ap.parse_args()
    import capstone
    target=json.loads((ROOT/'target.json').read_text())
    pin=json.loads((ROOT/'toolchain.json').read_text())['xboxrecomp']['revision']
    # A published copy of the SDK has no .git: the revision can't be checked, the
    # bundled tools are used as they are.
    if (SDK/'.git').exists():
        head=subprocess.check_output(['git','-C',str(SDK),'rev-parse','HEAD'],text=True).strip()
        if head!=pin:raise RuntimeError('framework revision does not match toolchain.json')
    else:head=pin
    source=(options.game_dir if options.game_dir else ROOT.parent/target['directory'])/target['executable']
    if hashlib.sha256(source.read_bytes()).hexdigest()!=target['sha256']:raise RuntimeError('unexpected XBE hash')
    WORK.mkdir(parents=True,exist_ok=True);GEN.mkdir(parents=True,exist_ok=True)
    xbe=WORK/'default.xbe';shutil.copyfile(source,xbe)
    dis=WORK/'disasm';ids=WORK/'func-id';abi=WORK/'abi'
    # Code reached only through data tables (vtable slots, this-adjusting
    # thunks and the methods behind them); one list per XBE, written by
    # tools/buscar_huerfanas.py from a previous disasm of that same XBE.
    seeds=ROOT/'tools/seeds'/('table_slots_'+target['sha256'][:8]+'.json')
    seed_args=['--seed-functions',str(seeds)] if seeds.exists() else []
    jobs=[('parse',['tools.xbe_parser',str(xbe),'--quiet','--json',str(WORK/'default_analysis.json')]),
          ('disasm',['tools.disasm',str(xbe),'--text-only','--extra-sections','D3D,D3DX,XGRPH,DSOUND,XPP',*seed_args,'-o',str(dis)]),
          ('identify',['tools.func_id',str(xbe),'--functions',str(dis/'functions.json'),'--strings',str(dis/'strings.json'),'--xrefs',str(dis/'xrefs.json'),'--output',str(ids)]),
          ('abi',['tools.abi_analysis',str(xbe),'--disasm-dir',str(dis),'--func-id-dir',str(ids),'--output-dir',str(abi)]),
          ('generate',['tools.recomp',str(xbe),'--all','--split','100','--disasm-dir',str(dis),'--func-id-dir',str(ids),'--abi-dir',str(abi),'--gen-dir',str(GEN)])]
    report={'framework_revision':head,'xbe_sha256':target['sha256'],'python':sys.version,'capstone':capstone.__version__,'stages':[],'section_policy':'.text plus D3D,D3DX,XGRPH,DSOUND,XPP; data/image sections and DOLBY excluded from initial CPU discovery; revisit if execution reaches an excluded address.'}
    show_progress = os.environ.get('RECOMP_FIX_INSTALL_PROGRESS') != '0'
    estimates = dict(STAGE_ESTIMATES)
    try:
        previous = json.loads((WORK/'pipeline.json').read_text())
        for stage in previous['stages']:
            if stage['returncode'] == 0 and stage['seconds'] >= 1:
                estimates[stage['stage']] = round(stage['seconds'])
    except (OSError, ValueError, TypeError, KeyError):
        pass
    for name,job_args in jobs:
        start=time.monotonic();log=WORK/(name+'.log');cmd=[sys.executable,'-m',*job_args]
        print(f'{name}: running; log {log}',flush=True)
        if show_progress:
            install_progress(name, start, estimates[name])
        # (2026-11-29) a line a minute while a stage runs: disasm and generate take
        # tens of minutes and printed nothing in between (issue #1).
        with log.open('w') as f:
            r=subprocess.Popen(cmd,cwd=SDK,stdout=f,stderr=subprocess.STDOUT)
            while True:
                try:r.wait(timeout=10 if show_progress else 60);break
                except subprocess.TimeoutExpired:
                    if show_progress:
                        install_progress(name, start, estimates[name])
                    else:
                        print(f'{name}: still running, {int((time.monotonic()-start)//60)} min (log {log.stat().st_size//1024} KB)',flush=True)
        report['stages'].append({'stage':name,'command':cmd,'returncode':r.returncode,'seconds':round(time.monotonic()-start,2)})
        (WORK/'pipeline.json').write_text(json.dumps(report,indent=2)+'\n')
        if r.returncode:
            print(log.read_text()[-5000:]);return r.returncode
        print(f'{name}: finished in {report["stages"][-1]["seconds"]} seconds',flush=True)
        if name=='disasm':
            if options.ghidra_export:
                merger=SDK/'tools/ghidra_naming/merge_names.py'
                cmd=[sys.executable,str(merger),'--export-dir',str(options.ghidra_export.resolve()),
                     '--out',str(WORK/'ghidra-names.json'),'--functions-json',str(dis/'functions.json'),'--apply']
                print(f'ghidra names: importing export from {options.ghidra_export}',flush=True)
                with (WORK/'ghidra-names.log').open('w') as f:
                    result=subprocess.run(cmd,cwd=SDK,stdout=f,stderr=subprocess.STDOUT)
                report['ghidra_names']={'command':cmd,'returncode':result.returncode}
                (WORK/'pipeline.json').write_text(json.dumps(report,indent=2)+'\n')
                if result.returncode:
                    print((WORK/'ghidra-names.log').read_text()[-5000:]);return result.returncode
                print((WORK/'ghidra-names.log').read_text(),flush=True)
            # These labels are confirmed in checked-in Ghidra analysis. Apply
            # them before func-id and code generation, even without an export.
            functions=json.loads((dis/'functions.json').read_text())
            by_start={entry['start']:entry for entry in functions}
            annotations=confirmed_function_names(ROOT)
            missing=sorted(set(annotations)-set(by_start))
            if missing:
                raise RuntimeError('confirmed Ghidra annotations do not match discovered functions: '+', '.join(missing))
            for address,function_name in annotations.items():
                by_start[address]['name']=function_name
            (dis/'functions.json').write_text(json.dumps(functions,indent=2)+'\n')
            report['confirmed_function_names']={'count':len(annotations),'addresses':sorted(annotations)}
            (WORK/'pipeline.json').write_text(json.dumps(report,indent=2)+'\n')
            registration_count=sum(bool(entry['name']) for entry in json.loads(
                (ROOT/'tools/ghidra/obiwan_script_registrations.json').read_text()
            )['registrations'])
            report['named_script_registration_stubs']=registration_count
            (WORK/'pipeline.json').write_text(json.dumps(report,indent=2)+'\n')
            print(f'applied {len(annotations)} confirmed function names, including {registration_count} named script registration stubs',flush=True)
    # Before the observed-entries file: the installer treats that file as "generation finished",
    # so an interrupted run must not leave it next to untranslated fences.
    report['legacy_fence_translations'] = fix_legacy_fences(GEN)
    subprocess.run([sys.executable, str(ROOT/'tools/make_obiwan_entry_stub.py')], check=True)
    subprocess.run([sys.executable, str(ROOT/'tools/generate_observed_entries.py'),
                    '--game-dir', str(source.parent), '--analysis-dir', str(WORK)], check=True)
    (WORK/'pipeline.json').write_text(json.dumps(report,indent=2)+'\n')
    return 0
if __name__=='__main__':sys.exit(main())
