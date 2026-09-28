"""公共只读UART证据算法。数据来自单一catalog；不持有UART/QMP控制句柄。"""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[3]/"tools"))
import json
import re
from course_catalog import descriptor, catalog, load
from terminal_screen import frames, matches
class OracleError(ValueError):
    pass


def content(spec: dict) -> bytes:
    if set(spec) == {'hex'}:
        return bytes.fromhex(spec['hex'])
    if set(spec) in ({'repeat_hex', 'repeat_count'}, {'prefix_hex', 'repeat_hex', 'repeat_count'}):
        if type(spec['repeat_count']) is not int or not 0 <= spec['repeat_count'] <= load()['terminal']['max_file_bytes']:
            raise OracleError('文件字节重复次数非法')
        unit = bytes.fromhex(spec['repeat_hex'])
        if len(unit) != 1:
            raise OracleError('重复内容必须是单个文件字节')
        return bytes.fromhex(spec.get('prefix_hex', '')) + unit * spec['repeat_count']
    raise OracleError('无法识别精确文件内容规则')


def load_scenario(group, variant='roundtrip'):
    data = descriptor(group)['scenario']
    return {**data['variants'][variant], 'case_id': data['case_id'], 'variant': variant}

def verify_inputs(scenario: dict, injections: list[dict], transcript: bytes) -> None:
    steps = scenario['steps']
    if len(injections) != len(steps):
        raise OracleError('实际串口输入次数与场景步骤数不同')
    previous_matched = previous_observed = 0
    for index, (step, sent) in enumerate(zip(steps, injections, strict=True)):
        matched = sent.get('matched_guest_offset')
        observed = sent.get('host_observed_guest_offset')
        marker = step['expect'].encode()
        if (sent.get('step') != index or sent.get('send_hex') != step['uart_input_hex']
                or type(matched) is not int or type(observed) is not int
                or not previous_observed <= matched - len(marker) < matched <= observed <= len(transcript)
                or matched <= previous_matched
                or transcript[matched - len(marker):matched] != marker):
            raise OracleError(f"实际输出提示或输入内容不匹配，步骤：{step['id']}")
        previous_matched, previous_observed = matched, observed


def verify_terminal(scenario: dict, transcript: bytes, injections: list[dict]) -> dict:
    verify_inputs(scenario, injections, transcript)
    checked = []
    for index, step in enumerate(scenario['steps'][:-1]):
        start = injections[index]['host_observed_guest_offset']
        end = injections[index + 1]['matched_guest_offset']
        response = transcript[start:end]
        if 'expected_stdout_hex' in step or 'expected_stdout' in step:
            expected = (bytes.fromhex(step['expected_stdout_hex']) if 'expected_stdout_hex' in step
                        else content(step['expected_stdout']))
            # 这些场景从shell提示后输入ASCII命令和LF；逐字回显及提交换行
            # 先于cat输出。明确比较完整区间，文件本身的换行和额外字节都保留。
            echo = bytes.fromhex(step['uart_input_hex'])
            if response != echo + expected + load()['terminal']['prompt'].encode():
                raise OracleError(f"{step['id']}: 本次cat命令的回显或文件输出字节与预期不同")
            checked.append({'step': step['id'], 'bytes': len(expected), 'kind': 'cat-exact'})
        if 'expected_diagnostic' in scenario['steps'][index + 1]:
            diagnostic = scenario['steps'][index + 1]['expected_diagnostic'].encode()
            if not response.endswith(diagnostic + load()['terminal']['prompt'].encode()):
                raise OracleError(f"{step['id']}: 编辑器退出后未恢复预期终端提示")
            if bytes.fromhex(load()['terminal']['alternate_screen_exit_hex']) not in response:
                raise OracleError(f"{step['id']}: 编辑器退出时未离开备用屏幕")
        if step.get('screens'):
            # 参数范围只取本次操作之后、下次注入之前已完成的帧，不能借先前画面。
            try:
                snapshots = frames(transcript[:end])
            except ValueError as error:
                raise OracleError(f"{step['id']}: 实际ANSI终端画面格式错误：{error}") from error
            snapshots = [frame for frame in snapshots if start < frame['offset'] <= end]
            position = 0
            for want in step['screens']:
                found = next((i for i in range(position, len(snapshots))
                              if matches(snapshots[i], want)), None)
                if found is None:
                    raise OracleError(f"{step['id']}: 未按顺序出现预期的完整终端画面：{want}")
                position = found + 1
            checked.append({'step': step['id'], 'kind': 'screen', 'frames': len(snapshots)})
    return {'case_id': scenario['case_id'], 'variant': scenario['variant'],
            'classification': 'BYTE_AND_SCREEN_ORACLE_PASS', 'checks': checked,
            'target_evidence': 'ACTUAL_UART_INJECTION_INTERVALS'}

def recovery_scenario(case_id):
    case=next(c for c in load()['cases'] if c['id']==case_id)
    policy=descriptor(case['group'])['observation']
    return case,[case['command'].encode()+b'\n',policy['followup'].encode(),policy['exit'].encode()]

def verify_recovery(case_id,output,injections):
    case,commands=recovery_scenario(case_id)
    policy=descriptor(case["group"])["observation"]
    prompt=policy["prompt"].encode(); plen=len(prompt)
    if len(injections)!=policy["prompt_count"]:
        raise ValueError(f"恢复场景应输入3条命令，实际{len(injections)}条")
    previous=0
    for index,(event,command) in enumerate(zip(injections,commands,strict=True)):
        matched=event['matched_guest_offset'];observed=event['host_observed_guest_offset']
        if (event['send_hex']!=command.hex() or not previous<=matched-plen<matched<=observed<=len(output)
                or output[matched-plen:matched]!=prompt):
            raise ValueError(f"第{index+1}条命令未在真实shell提示之后输入，或字节内容不符")
        previous=observed
    prompts=[i for i in range(len(output))if output.startswith(prompt,i)]
    cat=policy['cat_diagnostic'].encode();failure=policy['spawn_failure'].encode()
    if len(prompts)!=policy["prompt_count"] or output.count(cat)!=1:
        raise ValueError(f"预期3次shell提示、1次cat缺文件提示；实际{len(prompts)}次、{output.count(cat)}次")
    if not prompts[1]<output.index(cat)<prompts[2]:
        raise ValueError('后续cat没有在第二次与第三次shell提示之间实际执行')
    if case['kind']=='spawn-failure':
        if output.count(failure)!=1 or not prompts[0]<output.index(failure)<prompts[1]:
            raise ValueError('首次spawn失败后未出现下一次shell提示')
    elif failure in output:
        raise ValueError('应实际运行异常程序，却在spawn时被拒绝')
    if any(value.encode() in output for value in policy['forbidden']):
        raise ValueError('shell收到非法完成记录或stdin读取错误')

def verify_progress(case_id,transcript,injections):
    definition=next(g for g in load()['groups'] if g.get('observation',{}).get('kind')=='ordered-progress')
    scene=definition['scenario']
    markers=[x.encode() for x in definition['observation']['markers']]
    if case_id!=scene['case_id'] or len(injections)!=2:
        raise ValueError('并发场景应有启动命令和exit两次真实输入')
    previous=0
    for step,event in zip(scene['steps'],injections,strict=True):
        marker=step['expect'].encode();matched=event['matched_guest_offset'];observed=event['host_observed_guest_offset']
        if (event['send_hex']!=step['uart_input_hex'] or not previous<=matched-len(marker)<matched<=observed<=len(transcript)
            or transcript[matched-len(marker):matched]!=marker):
            raise ValueError('并发输入未按真实提示发送：'+step['id'])
        previous=observed
    positions=[]
    for marker in markers:
        if transcript.count(marker)!=1:
            raise ValueError(f'真实程序日志应恰好出现一次：{marker.decode().strip()}，实际{transcript.count(marker)}次')
        positions.append(transcript.index(marker))
    positions=dict(zip(definition['observation']['markers'],positions,strict=True))
    if any(positions[a]>=positions[b] for a,b in scene['required_relations']):
        raise ValueError('真实进展、隔离或完成次序不符')
    prompt=definition['observation']['prompt'].encode()
    prompts=[i for i in range(len(transcript)) if transcript.startswith(prompt,i)]
    if len(prompts)!=definition['observation']['prompt_count'] or not prompts[0]<min(positions.values())<max(positions.values())<prompts[-1]:
        raise ValueError('工作负载完成后未恢复正常shell提示并执行exit')

def verify_records(case_id, output, injections):
    row=next(r for r in load()['cases'] if r['id']==case_id)
    policy=descriptor(row['group'])['observation']
    RUN_LINE=re.compile(policy['record_pattern'].encode(),re.M)
    if RUN_LINE.search(output):
        rows=RUN_LINE.findall(output)
        if len(rows)!=policy["records"]:raise ValueError('实际child ID记录数不是2048')
        terminals=[m.start()for m in re.finditer(re.escape(policy['terminal'].encode()),output)]
        positions=[m.start()for m in RUN_LINE.finditer(output)]
        if len(terminals)!=policy["records"] or any(a>=b for a,b in zip(terminals,positions)):raise ValueError('child终态输出与对应实际完成次序不完整')
        for lang in [value.encode() for value in policy['languages']]:
            for run in range(policy["runs"]):
                selected=[(int(c),int(t))for l,r,c,t in rows if l==lang and r==str(run).encode()]
                if [c for c,t in selected]!=list(range(policy["cycles"])) or len({t for c,t in selected})!=policy["cycles"] or any(t<=0 for c,t in selected):raise ValueError('owner缺少256个互异正child ID或轮次错序')
                marker=policy['owner_pattern'].format(language=lang.decode(),run=run,cycles=policy['cycles']).encode()
                if output.count(marker)!=1:raise ValueError('owner完整完成/队列销毁结果缺失或重复')
        failures=output.count(policy['spawn_failure'].encode())
        if failures not in (0,1) or failures and policy['enomem_diagnostic'].encode() not in output:raise ValueError('非预期长负载spawn错误')
        expected=[f'soak-{lang} {run}\n'.encode()for lang in policy['command_languages'] for run in range(policy['runs'])]
        actual=[bytes.fromhex(e['send_hex'])for e in injections]
        if actual not in (expected,expected[1:]):raise ValueError('长负载真实UART刺激不是8owner固定序列')
    else:
        # 窗口可能从尚未打印的初始prompt开始；它不是错误后返回的两个prompt。
        prompt=policy['prompt'].encode()
        body=output[len(prompt):] if output.startswith(prompt) else output
        if body.count(policy['spawn_failure'].encode())!=1 or body.count(policy['missing_file'].encode())!=1 or body.count(prompt)!=2:raise ValueError('缺项后真实cat/两个恢复prompt不完整或重复')
        if [bytes.fromhex(e['send_hex'])for e in injections]!=[value.encode() for value in policy['recovery_inputs']]:raise ValueError('缺项恢复UART刺激次序不同')
    if re.search(policy['forbidden_pattern'].encode(),output):raise ValueError('真实程序/完成消息发生失败')


def verify(directory, oracle, variant, transcript, start, case_id):
    definition=next(g for g in load()['groups'] if g['id'].rsplit('/',1)[-1]==oracle)
    policy=definition['observation']
    events=json.loads((Path(directory)/'input-events.json').read_text())['events']
    injections=[]
    for event in events:
        if event.get('source')!='course-uart-after':continue
        position=event['matched_guest_offset']
        if start<=position<start+len(transcript):
            injections.append({'step':len(injections),'send_hex':event['hex'],
                'matched_guest_offset':position+len(bytes.fromhex(event['after_hex']))-start,
                'host_observed_guest_offset':event['host_observed_guest_offset']-start})
    kind=policy['kind']
    if kind=='terminal-session':verify_terminal(load_scenario(definition['id'],variant),transcript,injections)
    elif kind=='prompt-recovery':verify_recovery(case_id,transcript,injections)
    elif kind=='ordered-progress':verify_progress(case_id,transcript,injections)
    elif kind=='records-session':verify_records(case_id,transcript,injections)
    else:raise ValueError('未登记UART证据类型：'+kind)
