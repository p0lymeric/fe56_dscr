
from itertools import batched

def read_obj(file_name):
    vertices = []
    indices = []
    with open(file_name, 'rt') as mesh_file:
        for x in mesh_file.readlines():
            line = x.strip().split(' ')
            if line[0] == 'v':
                # stride = 24, offset = 0
                vertices.append(line[1])
                vertices.append(line[2])
                vertices.append(line[3])
                # offset = 3
                # For the case of a unit icosphere, normal is equal to position
                vertices.append(line[1])
                vertices.append(line[2])
                vertices.append(line[3])
            elif line[0] == 'f':
                indices.append(int(line[1]) - 1)
                indices.append(int(line[2]) - 1)
                indices.append(int(line[3]) - 1)
    return vertices, indices

def write_mesh(file, name, vertices, indices):
    file.write(f'inline constexpr GLfloat {name}_GL_VERTICES[{len(vertices)} * 6] = {{\n')
    for batch in batched(vertices, 6):
        file.write(f'    {", ".join(str(x) + 'f' for x in batch)},\n')
    file.write(f'}};\n')

    file.write(f'\n')

    file.write(f'inline constexpr GLuint {name}_GL_INDICES[{len(indices)}] = {{\n')
    for batch in batched(indices, 3):
        file.write(f'    {", ".join(str(x) for x in batch)},\n')
    file.write(f'}};\n')

def main():
    with open('mesh_icosphere.h', 'wt') as h_file:
        h_file.write(f'#pragma once\n\n')
        h_file.write(f'#include <QOpenGLWidget>\n\n')

        # vertices, indices = read_obj('icosphere2.obj')
        # write_mesh(h_file, 'UNIT_ICOSPHERE2', vertices, indices)
        # h_file.write(f'\n')

        # vertices, indices = read_obj('icosphere3.obj')
        # write_mesh(h_file, 'UNIT_ICOSPHERE3', vertices, indices)
        # h_file.write(f'\n')

        vertices, indices = read_obj('icosphere4.obj')
        write_mesh(h_file, 'UNIT_ICOSPHERE4', vertices, indices)

if __name__ == '__main__':
    main()
