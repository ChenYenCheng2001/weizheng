import time
def hot_a(n):
    x = 1.0
    for _ in range(n): x = x * 1.0000001 + 1e-9
    return x
def hot_b(n):
    x = 1.0
    for _ in range(n): x = x * 1.0000001 + 1e-9
    return x
end = time.perf_counter() + 4
while time.perf_counter() < end:
    hot_a(30000)
    hot_b(10000)
