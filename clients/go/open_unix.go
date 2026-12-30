//go:build !windows

package native

import (
	"errors"
	"io"
	"os"
	"strconv"
	"syscall"
)

// A descriptor the window left open for this program.
func open(where string) (io.Reader, io.Writer, error) {
	fd, err := strconv.Atoi(where)
	if err != nil || fd < 3 {
		return nil, nil, errors.New("not in a window")
	}
	syscall.CloseOnExec(fd)
	file := os.NewFile(uintptr(fd), "tuitron")
	return file, file, nil
}
