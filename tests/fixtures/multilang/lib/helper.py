def compute(value):
    return value * 2

def validate(data):
    if not data:
        raise ValueError("empty")
    return True
