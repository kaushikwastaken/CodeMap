import os
from lib.helper import compute

class App:
    def __init__(self, name):
        self.name = name

    def run(self):
        result = compute(42)
        print(result)

def main():
    app = App("demo")
    app.run()
