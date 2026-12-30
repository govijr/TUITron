package native

import (
	"errors"
	"io"
	"os"
)

// A pair of named pipes, one for each direction.
func open(where string) (io.Reader, io.Writer, error) {
	if where == "" {
		return nil, nil, errors.New("not in a window")
	}
	reader, err := os.OpenFile(where+"-out", os.O_RDONLY, 0)
	if err != nil {
		return nil, nil, err
	}
	writer, err := os.OpenFile(where+"-in", os.O_WRONLY, 0)
	if err != nil {
		reader.Close()
		return nil, nil, err
	}
	return reader, writer, nil
}
