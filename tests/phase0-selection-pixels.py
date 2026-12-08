import sys

from PIL import Image


def main(path):
    image = Image.open(path).convert("RGB")
    pixels = image.load()
    width, height = image.size

    magenta_columns = []
    for x in range(width):
        count = 0
        for y in range(height):
            red, green, blue = pixels[x, y]
            if red > 200 and green < 80 and blue > 200:
                count += 1
        if count:
            magenta_columns.append(x)

    runs = []
    for x in magenta_columns:
        if not runs or x != runs[-1][1] + 1:
            runs.append([x, x])
        else:
            runs[-1][1] = x
    runs = [run for run in runs if run[1] - run[0] > 40]
    if len(runs) < 2:
        raise RuntimeError("could not find the selected and unselected sprite bodies")

    def white_around(run):
        left = max(0, run[0] - 35)
        right = min(width, run[1] + 36)
        top = height
        bottom = 0
        for x in range(run[0], run[1] + 1):
            for y in range(height):
                red, green, blue = pixels[x, y]
                if red > 200 and green < 80 and blue > 200:
                    top = min(top, y)
                    bottom = max(bottom, y)
        top = max(0, top - 35)
        bottom = min(height, bottom + 36)
        count = 0
        for x in range(left, right):
            for y in range(top, bottom):
                red, green, blue = pixels[x, y]
                if red > 240 and green > 240 and blue > 240:
                    count += 1
        return count

    selected = white_around(runs[0])
    control = white_around(runs[1])
    print(f"selection hint pixels: selected={selected} unselected-control={control}")
    if selected < 100:
        raise RuntimeError("the selected independent kind has no visible native selection hint")
    if control > selected // 4:
        raise RuntimeError("the unselected control contains selection-hint pixels")


if __name__ == "__main__":
    main(sys.argv[1])
