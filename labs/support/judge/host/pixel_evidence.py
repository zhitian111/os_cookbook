"""完整P6像素比较算法；图案颜色/尺寸登记在唯一catalog。"""
from course_catalog import load
def verify_pixels(path, event):
    """仅读取公共运行层已经保存的P6；不持有QMP或UART发送接口。
    每个像素均检查，尺寸必须精确；最小逻辑帧由case显式要求16×16扩展。
    """
    data = path.read_bytes()
    head, separator, pixels = data.partition(b"\n255\n")
    tokens = b" ".join(line for line in head.splitlines() if not line.startswith(b"#")).split()
    if not separator or len(tokens) != 3 or tokens[0] != b"P6":
        raise ValueError("截图不是完整P6")
    width, height = map(int, tokens[1:])
    if (width, height) != (event["width"], event["height"]) or len(pixels) != width * height * 3:
        raise ValueError(f"截图尺寸/长度不符：{width}×{height}，{len(pixels)}字节")
    pattern = load()['pixel_patterns'].get(event['pattern'])
    if pattern is None:
        raise ValueError('未登记像素图案')
    colors=pattern['colors']
    for y in range(height):
        for x in range(width):
            kind=pattern['kind']
            if kind=='solid': expected=tuple(colors[0])
            elif kind=='checker': expected=tuple(colors[(x//pattern['cell']+y//pattern['cell'])%2])
            elif kind=='border': expected=tuple(colors[0 if y==0 else 1 if y==height-1 else 2 if x==0 else 3 if x==width-1 else 4])
            else: raise ValueError('未登记像素算法')
            offset = (y * width + x) * 3
            actual = tuple(pixels[offset:offset + 3])
            if actual != expected:
                raise ValueError(f"像素({x},{y})预期{expected}，实际{actual}")
