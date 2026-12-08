/* Matrix multiplication with MPI, second style.
 * Same steps and output as matrix_mpi.c, written with typedefs, macros,
 * calloc, and a summary struct. Default size is 10; pass N to change it. */
#include <stdio.h>
#include <stdlib.h>
#include <mpi.h>

#define DEFAULT_SIZE 10
#define PRINT_LIMIT  10
#define IDX(m, cols, r, c) ((m)[(r) * (cols) + (c)])

typedef int elem_t;

typedef struct {
    int *counts;   /* elements of A per rank */
    int *offsets;  /* starting element per rank */
    int *rows;     /* rows per rank */
} Layout;

static void make_layout(Layout *lay, int n, int procs) {
    lay->counts  = calloc(procs, sizeof(int));
    lay->offsets = calloc(procs, sizeof(int));
    lay->rows    = calloc(procs, sizeof(int));
    int pos = 0;
    for (int p = 0; p < procs; p++) {
        int r = n / procs + (p < n % procs ? 1 : 0);
        lay->rows[p]    = r;
        lay->counts[p]  = r * n;
        lay->offsets[p] = pos;
        pos += r * n;
    }
}

static void free_layout(Layout *lay) {
    free(lay->counts);
    free(lay->offsets);
    free(lay->rows);
}

static void fill_random(elem_t *m, int n) {
    for (int i = 0; i < n * n; i++)
        m[i] = (elem_t)(rand() % 10);
}

static void show(const char *label, const elem_t *m, int r, int c) {
    printf("%s (%d x %d):\n", label, r, c);
    for (int i = 0; i < r; i++) {
        for (int j = 0; j < c; j++)
            printf("%5d", IDX(m, c, i, j));
        putchar('\n');
    }
    putchar('\n');
}

/* Compute `nrows` rows of the product: out = rowsA * B. */
static void compute_block(const elem_t *rowsA, const elem_t *B, elem_t *out, int nrows, int n) {
    for (int i = 0; i < nrows; i++)
        for (int j = 0; j < n; j++) {
            elem_t acc = 0;
            for (int k = 0; k < n; k++)
                acc += IDX(rowsA, n, i, k) * IDX(B, n, k, j);
            IDX(out, n, i, j) = acc;
        }
}

int main(int argc, char **argv) {
    int rank, procs, n = DEFAULT_SIZE;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &procs);

    if (argc > 1) n = atoi(argv[1]);
    if (n < 1) {
        if (rank == 0) fprintf(stderr, "Usage: %s [N], N must be at least 1\n", argv[0]);
        MPI_Finalize();
        return EXIT_FAILURE;
    }

    Layout lay;
    make_layout(&lay, n, procs);

    int myRows = lay.rows[rank];
    elem_t *B        = calloc((size_t)n * n, sizeof(elem_t));
    elem_t *myA      = calloc((size_t)myRows * n + 1, sizeof(elem_t));
    elem_t *myC      = calloc((size_t)myRows * n + 1, sizeof(elem_t));
    elem_t *A = NULL, *C = NULL, *serialC = NULL;

    if (rank == 0) {
        srand(42);
        A       = calloc((size_t)n * n, sizeof(elem_t));
        C       = calloc((size_t)n * n, sizeof(elem_t));
        serialC = calloc((size_t)n * n, sizeof(elem_t));
        fill_random(A, n);
        fill_random(B, n);

        printf("Distributed matrix multiplication with MPI\n");
        printf("Matrix size: %d x %d * %d x %d, processes: %d\n\n", n, n, n, n, procs);
        if (n <= PRINT_LIMIT) {
            show("Matrix A", A, n, n);
            show("Matrix B", B, n, n);
        }
    }

    MPI_Barrier(MPI_COMM_WORLD);
    double tStart = MPI_Wtime();

    MPI_Bcast(B, n * n, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Scatterv(A, lay.counts, lay.offsets, MPI_INT,
                 myA, myRows * n, MPI_INT, 0, MPI_COMM_WORLD);
    compute_block(myA, B, myC, myRows, n);
    MPI_Gatherv(myC, myRows * n, MPI_INT,
                C, lay.counts, lay.offsets, MPI_INT, 0, MPI_COMM_WORLD);

    double tParallel = MPI_Wtime() - tStart;

    for (int p = 0; p < procs; p++) {
        MPI_Barrier(MPI_COMM_WORLD);
        if (p == rank && myRows > 0)
            printf("Rank %d computed rows %d to %d\n",
                   rank, lay.offsets[rank] / n, lay.offsets[rank] / n + myRows - 1);
        fflush(stdout);
    }

    if (rank == 0) {
        if (n <= PRINT_LIMIT) show("Result matrix C = A x B", C, n, n);

        double t0 = MPI_Wtime();
        compute_block(A, B, serialC, n, n);
        double tSerial = MPI_Wtime() - t0;

        int matches = 1;
        for (int i = 0; i < n * n && matches; i++)
            matches = (C[i] == serialC[i]);

        printf("\nPerformance Results\n-------------------\n");
        printf("Parallel time (MPI) : %.6f seconds\n", tParallel);
        printf("Serial time (check) : %.6f seconds\n", tSerial);
        printf("Verification        : %s\n",
               matches ? "PASSED (matches serial result)" : "FAILED");

        free(A); free(C); free(serialC);
    }

    free(B); free(myA); free(myC);
    free_layout(&lay);
    MPI_Finalize();
    return EXIT_SUCCESS;
}
